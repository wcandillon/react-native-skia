import { importSkia } from "../../renderer/__tests__/setup";
import { NodeType } from "../../dom/types";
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
    // Nothing to compose: the displacement map takes the shader itself, and
    // has no image filter as input.
    expect(
      commands.filter(
        (command) => command.type === CommandType.ComposeImageFilter
      )
    ).toHaveLength(0);
  });

  it("counts the image filters a <Blend> takes", () => {
    const { Skia } = importSkia();
    const recorder = new Recorder(Skia);
    const offset = (children: Node[] = []) =>
      node(NodeType.OffsetImageFilter, { x: 0, y: 0 }, children);
    visit(recorder, [
      node(NodeType.Rect, { x: 0, y: 0, width: 10, height: 10 }, [
        offset(),
        node(NodeType.Blend, { mode: "multiply" }, [
          // One filter once composed with its input.
          offset([offset()]),
          // One filter, and the shader it takes.
          node(
            NodeType.DisplacementMapImageFilter,
            { channelX: "r", channelY: "g", scale: 1 },
            [node(NodeType.Turbulence, { freqX: 1, freqY: 1, octaves: 1 })]
          ),
          node(NodeType.Blend, { mode: "screen" }, [offset(), offset()]),
        ]),
      ]),
    ]);
    const blends = flatten(recorder.commands)
      .filter(
        (command) => command.imageFilterType === NodeType.BlendImageFilter
      )
      .map((command) => command.children);
    expect(blends).toEqual([2, 3]);
  });
});
