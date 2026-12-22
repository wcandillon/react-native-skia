import { importSkia } from "../../renderer/__tests__/setup";
import { NodeType } from "../../dom/types";
import type { JSIRecorder } from "../../skia/types/Recorder";
import type { Node } from "../Node";
import type { Command } from "../Recorder/Core";
import { CommandType, isGroup } from "../Recorder/Core";
import { Recorder } from "../Recorder/Recorder";
import { visit } from "../Recorder/Visitor";

const node = (
  type: NodeType,
  props: object = {},
  children: Node[] = []
): Node => ({ type, props, children });

// The commands in recording order, without the groups.
const flatten = (commands: Command[]): Command[] =>
  commands.flatMap((command) =>
    isGroup(command) ? flatten(command.children) : [command]
  );

describe("visit", () => {
  it("records a <Blend> of shaders as the input of an image filter", () => {
    const { Skia } = importSkia();
    const recorder = new Recorder(Skia);
    visit(recorder, [
      node(NodeType.Rect, { x: 0, y: 0, width: 10, height: 10 }, [
        node(
          NodeType.DisplacementMapImageFilter,
          { channelX: "r", channelY: "g", scale: 1 },
          [
            node(NodeType.Blend, { mode: "multiply" }, [
              node(NodeType.Turbulence, { freqX: 1, freqY: 1, octaves: 1 }),
              node(NodeType.FractalNoise, { freqX: 1, freqY: 1, octaves: 1 }),
            ]),
          ]
        ),
      ]),
    ]);
    const commands = flatten(recorder.commands);
    const declarations = commands
      .filter(
        (command) =>
          command.type === CommandType.PushShader ||
          command.type === CommandType.PushImageFilter
      )
      .map((command) => command.shaderType ?? command.imageFilterType);
    // The blend comes after the shaders it blends, the filter after its input.
    expect(declarations).toEqual([
      NodeType.Turbulence,
      NodeType.FractalNoise,
      NodeType.Blend,
      NodeType.DisplacementMapImageFilter,
    ]);
    const blend = commands.find(
      (command) =>
        command.type === CommandType.PushShader &&
        command.shaderType === NodeType.Blend
    );
    expect(blend?.children).toBe(2);
    // A shader does not compose with its children: only the image filter
    // composes with its input.
    expect(
      commands.filter(
        (command) => command.type === CommandType.ComposeImageFilter
      )
    ).toHaveLength(1);
  });
});

describe("visit with a recorder that keeps the nodes", () => {
  // Records which nodes are visited (by their id) and which are retained.
  const setup = () => {
    const gone = new Set<number>();
    const log: string[] = [];
    let lastHandle = 0;
    const retain = jest.fn((buffer: ArrayBuffer, count: number) => {
      const handles = new Float64Array(buffer, 0, count);
      const known = handles.every((handle) => !gone.has(handle));
      handles.forEach((handle, i) => {
        if (gone.has(handle)) {
          handles[i] = 0;
        } else if (known) {
          log.push(`retain ${handle}`);
        }
      });
      return known;
    });
    const recorder = new Proxy({} as Record<string, unknown>, {
      get: (_, name) => {
        switch (name) {
          case "retain":
            return retain;
          case "restoreGroup":
            return () => ++lastHandle;
          case "drawRect":
            return ({ id }: { id: number }) => log.push(`record ${id}`);
          default:
            return () => {};
        }
      },
    }) as unknown as JSIRecorder;
    const take = () => log.splice(0, log.length);
    return { recorder, retain, gone, take };
  };
  const rects = (count: number) =>
    Array.from({ length: count }, (_, id) => node(NodeType.Rect, { id }));

  it("retains the nodes that are the same, a run in one call", () => {
    const { recorder, retain, take } = setup();
    const root = rects(5);
    visit(recorder, root);
    expect(retain).not.toHaveBeenCalled();
    expect(take()).toHaveLength(5);
    // React clones the node it changes.
    const next = [...root];
    next[2] = node(NodeType.Rect, { id: 20 });
    visit(recorder, next);
    expect(take()).toEqual([
      "retain 1",
      "retain 2",
      "record 20",
      "retain 4",
      "retain 5",
    ]);
    expect(retain).toHaveBeenCalledTimes(2);
  });

  it("retains the siblings of a node that changed below a parent", () => {
    const { recorder, take } = setup();
    const [a, b, c] = rects(3);
    visit(recorder, [node(NodeType.Group, {}, [a, b]), c]);
    take();
    visit(recorder, [
      node(NodeType.Group, {}, [a, node(NodeType.Rect, { id: 9 })]),
      c,
    ]);
    expect(take()).toEqual([
      `retain ${a.handle}`,
      "record 9",
      `retain ${c.handle}`,
    ]);
  });

  it("records the nodes the recorder does not have anymore", () => {
    const { recorder, gone, take } = setup();
    const root = rects(4);
    visit(recorder, root);
    take();
    gone.add(root[1].handle!);
    visit(recorder, root);
    expect(take()).toEqual(["retain 1", "record 1", "retain 3", "retain 4"]);
    // It has a handle again.
    visit(recorder, root);
    expect(take()).toEqual(["retain 1", "retain 5", "retain 3", "retain 4"]);
  });

  it("retains more nodes than fit in one call", () => {
    const { recorder, retain, take } = setup();
    const root = rects(2500);
    visit(recorder, root);
    take();
    visit(recorder, root);
    expect(take()).toEqual(root.map(({ handle }) => `retain ${handle}`));
    expect(retain).toHaveBeenCalledTimes(3);
  });
});
