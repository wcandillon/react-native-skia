// The native container records the scene into a native display list. On
// screen the store of the canvas presents it on the view (which owns it), and
// the container drives animations through the view id only. These tests pin
// down that no recorder, display list or picture is captured by a worklet,
// that the wrappers are disposed once the view owns the recording, that
// unmount leaves the view's last frame in place, that offscreen rendering
// plays the display list into a picture, that the JS thread reads no shared
// value (the mapper does, on the UI thread) except for a snapshot, that the
// mapper restarts when present() returns a reader and only then, and that a
// recording that fails never throws out of React's commit.
//
// When present() returns a reader is up to the native side: see testPresent in
// cpp-tests/RecorderTest.cpp. The store here follows the same rules.

type MockPicture = { dispose: jest.Mock };
type MockList = { makePicture: jest.Mock; dispose: jest.Mock };
type MockRecorder = {
  args: unknown[];
  list: MockList;
  finish: jest.Mock;
  dispose: jest.Mock;
};
type MockReader = { id: number; sharedValues: unknown[] };
type MockStore = {
  reader: MockReader | null;
  present: jest.Mock;
  dispose: jest.Mock;
};

const mockRecorders: MockRecorder[] = [];
const mockPictures: MockPicture[] = [];
const mockStores: MockStore[] = [];
let mockSharedValues: unknown[] = [];
let mockLastReaderId = 100;
// Whether the value store holds what the recording reads.
let mockIsCurrent = false;
let mockHasReanimated4 = true;
const mockStartMapper = jest.fn((..._args: unknown[]) => 42);
const mockStopMapper = jest.fn();
const mockVisit = jest.fn();

jest.mock("../../external/reanimated/ReanimatedProxy", () => ({
  __esModule: true,
  default: {
    startMapper: (mapper: unknown, deps: unknown) =>
      mockStartMapper(mapper, deps),
    stopMapper: (id: number) => mockStopMapper(id),
  },
}));

jest.mock("../../external/reanimated/renderHelpers", () => ({
  HAS_REANIMATED_3: true,
  get HAS_REANIMATED_4() {
    return mockHasReanimated4;
  },
  REANIMATED_VERSION_MAJOR: 4,
}));

jest.mock("../Recorder/Visitor", () => ({
  visit: (...args: unknown[]) => mockVisit(...args),
}));
jest.mock("../../skia/NativeSetup", () => ({}));
jest.mock("../../views/api", () => ({}));

const mockRecorder = (...args: unknown[]): MockRecorder => {
  const list: MockList = {
    makePicture: jest.fn(() => {
      const picture = { dispose: jest.fn() };
      mockPictures.push(picture);
      return picture;
    }),
    dispose: jest.fn(),
  };
  const recorder: MockRecorder = {
    args,
    list,
    finish: jest.fn(() => list),
    dispose: jest.fn(),
  };
  mockRecorders.push(recorder);
  return recorder;
};

const mockStore = () => {
  const store: MockStore = {
    reader: null,
    present: jest.fn(() => {
      const read = store.reader?.sharedValues ?? [];
      const isSame =
        read.length === mockSharedValues.length &&
        mockSharedValues.every((value) => read.includes(value));
      if (isSame && (mockIsCurrent || read.length === 0)) {
        return null;
      }
      const reader = { id: ++mockLastReaderId, sharedValues: mockSharedValues };
      store.reader = mockSharedValues.length > 0 ? reader : null;
      return reader;
    }),
    dispose: jest.fn(() => {
      store.reader = null;
    }),
  };
  mockStores.push(store);
  return store;
};

const mockSkia = { Recorder: mockRecorder, CanvasStore: mockStore };

type TestContainer = {
  redraw: () => void;
  recordAfterCommit: () => void;
  unmount: () => void;
  drawOnCanvas: (canvas: unknown) => void;
  readSharedValues: () => void;
};

const setup = (nativeId = 7) => {
  const SkiaViewApi = {
    setJSIProperty: jest.fn(),
    applyUpdates: jest.fn(),
  };
  (globalThis as unknown as { SkiaViewApi: unknown }).SkiaViewApi = SkiaViewApi;
  let container: TestContainer | null = null;
  // The module reads SkiaViewApi from globalThis when it loads.
  jest.isolateModules(() => {
    const { createContainer } = require("../Container.native");
    container = createContainer(mockSkia, nativeId);
  });
  return { SkiaViewApi, container: container! as TestContainer };
};

beforeEach(() => {
  mockRecorders.length = 0;
  mockPictures.length = 0;
  mockStores.length = 0;
  mockLastReaderId = 100;
  mockSharedValues = [];
  mockIsCurrent = false;
  mockHasReanimated4 = true;
  mockStartMapper.mockClear();
  mockStopMapper.mockClear();
  mockVisit.mockReset();
});

const withDev = (dev: boolean, fn: () => void) => {
  const globals = globalThis as unknown as { __DEV__: boolean };
  const previous = globals.__DEV__;
  globals.__DEV__ = dev;
  try {
    fn();
  } finally {
    globals.__DEV__ = previous;
  }
};

describe("NativeContainer", () => {
  it("presents the display list and starts no mapper for a static scene", () => {
    const { container } = setup();
    container.redraw();
    expect(mockRecorders[0].finish).toHaveBeenCalledTimes(1);
    expect(mockStores[0].present).toHaveBeenCalledTimes(1);
    expect(mockStores[0].present).toHaveBeenCalledWith(
      7,
      mockRecorders[0].list
    );
    expect(mockStartMapper).not.toHaveBeenCalled();
    expect(mockStopMapper).not.toHaveBeenCalled();
  });

  it("disposes the wrappers once the view owns the recording", () => {
    const { container } = setup();
    container.redraw();
    const { dispose, list } = mockRecorders[0];
    expect(dispose).toHaveBeenCalledTimes(1);
    expect(list.dispose).toHaveBeenCalledTimes(1);
    // The view must hold the recording before the wrapper lets go of it.
    expect(list.dispose.mock.invocationCallOrder[0]).toBeGreaterThan(
      mockStores[0].present.mock.invocationCallOrder[0]
    );
  });

  it("drives animations through the view id and the shared values only", () => {
    const sv = { value: 0 };
    mockSharedValues = [sv];
    const { SkiaViewApi, container } = setup();
    container.redraw();
    expect(mockStartMapper).toHaveBeenCalledTimes(1);
    const [mapper, deps] = mockStartMapper.mock.calls[0] as unknown as [
      () => void,
      unknown[],
    ];
    expect(deps).toEqual([sv]);
    mapper();
    // The reader tells the value store which shared values these are.
    expect(SkiaViewApi.applyUpdates).toHaveBeenCalledWith(7, 101, [sv]);
    // Nothing else reaches the worklet: the only view call it makes is
    // applyUpdates.
    expect(SkiaViewApi.setJSIProperty).not.toHaveBeenCalled();
    expect(mockStores[0].present).toHaveBeenCalledTimes(1);
  });

  it("reads the shared values on the UI thread only, through the mapper", () => {
    mockSharedValues = [{ value: 0 }];
    const { SkiaViewApi, container } = setup();
    container.redraw();
    // On Reanimated 4, reading a shared value on the JS thread blocks on the
    // UI thread: the recording reaches the view unread, and the first run of
    // the mapper (on the UI thread) supplies every value at once.
    expect(SkiaViewApi.applyUpdates).not.toHaveBeenCalled();
    expect(mockStartMapper).toHaveBeenCalledTimes(1);
  });

  it("stops the previous mapper and replaces the display list on redraw", () => {
    mockSharedValues = [{ value: 0 }];
    const { container } = setup();
    container.redraw();
    container.redraw();
    expect(mockStopMapper).toHaveBeenCalledWith(42);
    expect(mockStores[0].present).toHaveBeenLastCalledWith(
      7,
      mockRecorders[1].list
    );
  });

  it("goes on with the mapper while the shared values are the same", () => {
    const a = { value: 0 };
    const b = { value: 0 };
    mockSharedValues = [a, b];
    const { SkiaViewApi, container } = setup();
    container.redraw();
    expect(mockStartMapper).toHaveBeenCalledTimes(1);
    // The mapper has read them: the store has what the next recording reads.
    mockIsCurrent = true;
    mockSharedValues = [b, a];
    container.redraw();
    expect(mockStores[0].present).toHaveBeenLastCalledWith(
      7,
      mockRecorders[1].list
    );
    expect(mockStartMapper).toHaveBeenCalledTimes(1);
    expect(mockStopMapper).not.toHaveBeenCalled();
    // A snapshot reads them in the order of the reader.
    container.readSharedValues();
    expect(SkiaViewApi.applyUpdates).toHaveBeenLastCalledWith(7, 101, [a, b]);
  });

  it("starts another mapper for other shared values or unread ones", () => {
    const a = { value: 0 };
    const b = { value: 0 };
    mockSharedValues = [a, b];
    const { container } = setup();
    container.redraw();
    mockIsCurrent = true;
    // One fewer: the mapper would keep reading it.
    mockSharedValues = [a];
    container.redraw();
    expect(mockStartMapper).toHaveBeenCalledTimes(2);
    expect(mockStartMapper).toHaveBeenLastCalledWith(expect.anything(), [a]);
    // As many, but not the same.
    mockSharedValues = [b];
    container.redraw();
    expect(mockStartMapper).toHaveBeenCalledTimes(3);
    // The same, read another way: a mapper only runs again as it starts, or
    // when a value changes.
    mockIsCurrent = false;
    container.redraw();
    expect(mockStartMapper).toHaveBeenCalledTimes(4);
    expect(mockStopMapper).toHaveBeenCalledTimes(3);
    // None.
    mockIsCurrent = true;
    mockSharedValues = [];
    container.redraw();
    expect(mockStartMapper).toHaveBeenCalledTimes(4);
    expect(mockStopMapper).toHaveBeenCalledTimes(4);
  });

  it("keeps one store from the first recording to the unmount", () => {
    mockSharedValues = [{ value: 0 }];
    const { container } = setup();
    container.redraw();
    container.redraw();
    expect(mockStores).toHaveLength(1);
    expect(mockRecorders[0].args[0]).toBe(mockStores[0]);
    expect(mockRecorders[1].args).toEqual(mockRecorders[0].args);
    container.unmount();
    // Which is what lets go of the shared values.
    expect(mockStores[0].dispose).toHaveBeenCalledTimes(1);
    expect(mockStores[0].reader).toBeNull();
    // A recording played offscreen reads its own values.
    const offscreen = setup(-1);
    offscreen.container.redraw();
    expect(mockStores).toHaveLength(1);
    expect(mockRecorders[2].args).toEqual([]);
  });

  it("keeps the mapper when the view does not take the display list", () => {
    const sv = { value: 0 };
    mockSharedValues = [sv];
    const { SkiaViewApi, container } = setup();
    container.redraw();
    mockStores[0].present.mockImplementationOnce(() => {
      throw new Error("play failed");
    });
    mockSharedValues = [{ value: 1 }];
    expect(() => container.redraw()).toThrow("play failed");
    expect(mockRecorders[1].list.dispose).toHaveBeenCalledTimes(1);
    expect(mockRecorders[1].dispose).toHaveBeenCalledTimes(1);
    expect(mockStopMapper).not.toHaveBeenCalled();
    container.readSharedValues();
    expect(SkiaViewApi.applyUpdates).toHaveBeenLastCalledWith(7, 101, [sv]);
  });

  it("stops the mapper and keeps the last frame on the view on unmount", () => {
    mockSharedValues = [{ value: 0 }];
    const { container } = setup();
    container.redraw();
    container.unmount();
    expect(mockStopMapper).toHaveBeenCalledWith(42);
    // The native view can outlive the React tree (exit animations, screen
    // transitions) and keeps drawing its last frame until it is torn down,
    // which is when it releases the recording: unmount must not clear it.
    expect(mockStores[0].present).toHaveBeenCalledTimes(1);
    // The unmount commit triggers a last redraw: it must not resurrect a
    // recording for the view.
    container.redraw();
    expect(mockRecorders).toHaveLength(1);
    expect(mockStartMapper).toHaveBeenCalledTimes(1);
  });

  it("reads the shared values on this thread for a snapshot", () => {
    const sv = { value: 0 };
    mockSharedValues = [sv];
    const { SkiaViewApi, container } = setup();
    container.redraw();
    expect(SkiaViewApi.applyUpdates).not.toHaveBeenCalled();
    // A snapshot taken before the mapper's first run (in the commit that
    // installed the recording) draws the current values: they are read here,
    // into the recording the view owns.
    container.readSharedValues();
    expect(SkiaViewApi.applyUpdates).toHaveBeenCalledTimes(1);
    expect(SkiaViewApi.applyUpdates).toHaveBeenCalledWith(7, 101, [sv]);
    // The read goes to the recording of the last commit.
    const sv2 = { value: 1 };
    mockSharedValues = [sv2];
    container.redraw();
    container.readSharedValues();
    expect(SkiaViewApi.applyUpdates).toHaveBeenLastCalledWith(7, 102, [sv2]);
    // Nothing to read after unmount: the view keeps its last frame as is.
    container.unmount();
    container.readSharedValues();
    expect(SkiaViewApi.applyUpdates).toHaveBeenCalledTimes(2);
  });

  it("reads nothing for a snapshot of a static scene or offscreen", () => {
    const { SkiaViewApi, container } = setup();
    container.redraw();
    container.readSharedValues();
    expect(SkiaViewApi.applyUpdates).not.toHaveBeenCalled();
    mockSharedValues = [{ value: 0 }];
    const offscreen = setup(-1);
    offscreen.container.redraw();
    offscreen.container.readSharedValues();
    expect(offscreen.SkiaViewApi.applyUpdates).not.toHaveBeenCalled();
  });

  it("keeps reading for the view after a recording that failed", () => {
    mockSharedValues = [{ value: 0 }];
    const { SkiaViewApi, container } = setup();
    container.recordAfterCommit();
    mockVisit.mockImplementationOnce(() => {
      throw new Error("Invalid shader type: skBlurImageFilter");
    });
    const error = jest.spyOn(console, "error").mockImplementation(() => {});
    try {
      container.recordAfterCommit();
    } finally {
      error.mockRestore();
    }
    // The view still draws the previous recording, and its mapper goes on.
    expect(mockStopMapper).not.toHaveBeenCalled();
    container.readSharedValues();
    expect(SkiaViewApi.applyUpdates).toHaveBeenCalledWith(
      7,
      101,
      mockSharedValues
    );
  });

  it("reports the missing Reanimated support when it is created", () => {
    mockHasReanimated4 = false;
    // The container is created while the <Canvas> renders, where an error
    // boundary can catch this. The recording runs inside React's commit,
    // where nothing could.
    expect(() => setup()).toThrow(/react-native-worklets/);
  });

  it("records the current values without Reanimated 4 in production", () => {
    const sv = { value: 0 };
    mockSharedValues = [sv];
    mockHasReanimated4 = false;
    const error = jest.spyOn(console, "error").mockImplementation(() => {});
    try {
      withDev(false, () => {
        const { SkiaViewApi, container } = setup();
        expect(error).toHaveBeenCalledTimes(1);
        expect(error.mock.calls[0][0]).toMatch(/react-native-worklets/);
        // The recording still reaches the view, with the current values, and
        // the commit completes.
        container.recordAfterCommit();
        expect(mockStores[0].present).toHaveBeenCalledTimes(1);
        // No mapper will read the shared values: they are read once, here,
        // into the recording the view already owns (the update would find
        // no recording before present()).
        expect(SkiaViewApi.applyUpdates).toHaveBeenCalledTimes(1);
        expect(SkiaViewApi.applyUpdates).toHaveBeenCalledWith(7, 101, [sv]);
        expect(
          SkiaViewApi.applyUpdates.mock.invocationCallOrder[0]
        ).toBeGreaterThan(mockStores[0].present.mock.invocationCallOrder[0]);
        // Every commit reads them, those that read the same ones included.
        mockIsCurrent = true;
        container.recordAfterCommit();
        expect(SkiaViewApi.applyUpdates).toHaveBeenCalledTimes(2);
        expect(SkiaViewApi.applyUpdates).toHaveBeenLastCalledWith(7, 101, [sv]);
        expect(mockStartMapper).not.toHaveBeenCalled();
        expect(mockStopMapper).not.toHaveBeenCalled();
        expect(error).toHaveBeenCalledTimes(1);
      });
    } finally {
      error.mockRestore();
    }
  });

  it("reports a recording that fails on screen and keeps the last frame", () => {
    mockSharedValues = [{ value: 0 }];
    const { container } = setup();
    container.recordAfterCommit();
    const failure = new Error("Invalid shader type: skBlurImageFilter");
    mockVisit.mockImplementationOnce(() => {
      throw failure;
    });
    const error = jest.spyOn(console, "error").mockImplementation(() => {});
    try {
      // React swaps the committed tree in only after this returns: it must
      // not throw.
      expect(() => container.recordAfterCommit()).not.toThrow();
      expect(error).toHaveBeenCalledWith(failure);
    } finally {
      error.mockRestore();
    }
    // The view keeps the recording it has, and the mapper that animates it;
    // the failed one is let go of.
    expect(mockStores[0].present).toHaveBeenCalledTimes(1);
    expect(mockRecorders).toHaveLength(2);
    expect(mockRecorders[1].dispose).toHaveBeenCalledTimes(1);
    expect(mockStopMapper).not.toHaveBeenCalled();
    // The next commit records again.
    container.recordAfterCommit();
    expect(mockStores[0].present).toHaveBeenLastCalledWith(
      7,
      mockRecorders[2].list
    );
    expect(mockStartMapper).toHaveBeenCalledTimes(2);
  });

  it("throws a recording that fails offscreen from drawOnCanvas", () => {
    const { container } = setup(-1);
    container.recordAfterCommit();
    const failure = new Error("Invalid shader type: skBlurImageFilter");
    mockVisit.mockImplementationOnce(() => {
      throw failure;
    });
    const error = jest.spyOn(console, "error").mockImplementation(() => {});
    try {
      expect(() => container.recordAfterCommit()).not.toThrow();
      // Offscreen rendering asks for this very frame: the error reaches it
      // through drawOnCanvas, not the console.
      expect(error).not.toHaveBeenCalled();
    } finally {
      error.mockRestore();
    }
    const canvas = { drawPicture: jest.fn() };
    expect(() => container.drawOnCanvas(canvas)).toThrow(failure);
    expect(canvas.drawPicture).not.toHaveBeenCalled();
    // The previous frame is kept, the failed recorder is disposed.
    expect(mockPictures).toHaveLength(1);
    expect(mockPictures[0].dispose).not.toHaveBeenCalled();
    expect(mockRecorders[1].dispose).toHaveBeenCalledTimes(1);
    // The next commit draws again.
    container.recordAfterCommit();
    container.drawOnCanvas(canvas);
    expect(canvas.drawPicture).toHaveBeenCalledWith(mockPictures[1]);
    expect(mockPictures[0].dispose).toHaveBeenCalledTimes(1);
  });

  it("keeps the last picture when a recording fails to play offscreen", () => {
    const { container } = setup(-1);
    container.redraw();
    const recorder = mockSkia.Recorder();
    recorder.list.makePicture.mockImplementation(() => {
      throw new Error("play failed");
    });
    mockSkia.Recorder = () => recorder;
    try {
      expect(() => container.redraw()).toThrow("play failed");
    } finally {
      mockSkia.Recorder = mockRecorder;
    }
    expect(recorder.dispose).toHaveBeenCalledTimes(1);
    expect(mockPictures[0].dispose).not.toHaveBeenCalled();
    const canvas = { drawPicture: jest.fn() };
    container.drawOnCanvas(canvas);
    expect(canvas.drawPicture).toHaveBeenCalledWith(mockPictures[0]);
  });

  it("plays the recording into a picture offscreen", () => {
    mockSharedValues = [{ value: 0 }];
    const { SkiaViewApi, container } = setup(-1);
    container.redraw();
    expect(SkiaViewApi.setJSIProperty).not.toHaveBeenCalled();
    expect(mockStartMapper).not.toHaveBeenCalled();
    // makePicture() reads the shared values itself, on this thread: the
    // display list must still hold them, so it is not presented first.
    expect(mockStores).toHaveLength(0);
    expect(mockRecorders[0].list.makePicture).toHaveBeenCalledTimes(1);
    expect(mockRecorders[0].dispose).toHaveBeenCalledTimes(1);
    const canvas = { drawPicture: jest.fn() };
    container.drawOnCanvas(canvas);
    expect(canvas.drawPicture).toHaveBeenCalledWith(mockPictures[0]);
    // A new commit replaces the picture; unmount releases the last one.
    container.redraw();
    expect(mockPictures[0].dispose).toHaveBeenCalledTimes(1);
    container.unmount();
    expect(mockPictures[1].dispose).toHaveBeenCalledTimes(1);
    expect(() => container.drawOnCanvas(canvas)).toThrow();
  });
});
