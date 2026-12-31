/** The textures that images are made of, on the device that Skia draws with. */
import { SkiaValidationError } from "../types/Errors";

import type { WebContext } from "./Host";

/**
 * An RGBA texture of the device. A size over the limit of the device throws
 * a SkiaValidationError: createTexture() would return an invalid texture,
 * which draws nothing, and only report the error on the device.
 */
export const createImageTexture = (
  ctx: WebContext,
  width: number,
  height: number,
  mipLevelCount = 1
) => {
  const { device } = ctx;
  const limit = device.limits.maxTextureDimension2D;
  if (width > limit || height > limit) {
    throw new SkiaValidationError(
      `An image of ${width}x${height} is too large for the GPU: its textures have at most ${limit} pixels on a side`
    );
  }
  return device.createTexture({
    size: [width, height],
    mipLevelCount,
    format: "rgba8unorm",
    usage:
      GPUTextureUsage.TEXTURE_BINDING |
      GPUTextureUsage.COPY_DST |
      GPUTextureUsage.COPY_SRC |
      GPUTextureUsage.RENDER_ATTACHMENT,
  });
};

export const mipLevelCountOf = (width: number, height: number) =>
  Math.floor(Math.log2(Math.max(width, height))) + 1;

// Each level is the previous one drawn at half its size, with a linear
// sampler: a triangle that covers the target.
const DOWNSAMPLE = /* wgsl */ `
struct Vertex {
  @builtin(position) position: vec4f,
  @location(0) uv: vec2f,
}

@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var linear: sampler;

@vertex fn vs(@builtin(vertex_index) index: u32) -> Vertex {
  let uv = vec2f(f32((index << 1) & 2), f32(index & 2));
  return Vertex(vec4f(uv * vec2f(2, -2) + vec2f(-1, 1), 0, 1), uv);
}

@fragment fn fs(in: Vertex) -> @location(0) vec4f {
  return textureSample(source, linear, in.uv);
}
`;

const downsamplers = new WeakMap<
  GPUDevice,
  { pipeline: GPURenderPipeline; sampler: GPUSampler }
>();

const downsamplerOf = (device: GPUDevice) => {
  let downsampler = downsamplers.get(device);
  if (downsampler === undefined) {
    const module = device.createShaderModule({ code: DOWNSAMPLE });
    downsampler = {
      pipeline: device.createRenderPipeline({
        layout: "auto",
        vertex: { module },
        fragment: { module, targets: [{ format: "rgba8unorm" }] },
      }),
      sampler: device.createSampler({
        minFilter: "linear",
        magFilter: "linear",
      }),
    };
    downsamplers.set(device, downsampler);
  }
  return downsampler;
};

/**
 * Fills the mip levels of a texture of createImageTexture() from the first
 * one. Its pixels are premultiplied, so they average as they are.
 */
export const generateMipmaps = (ctx: WebContext, texture: GPUTexture) => {
  const { device } = ctx;
  const { pipeline, sampler } = downsamplerOf(device);
  const encoder = device.createCommandEncoder();
  const view = (baseMipLevel: number) =>
    texture.createView({ baseMipLevel, mipLevelCount: 1 });
  for (let level = 1; level < texture.mipLevelCount; level++) {
    const pass = encoder.beginRenderPass({
      colorAttachments: [
        { view: view(level), loadOp: "clear", storeOp: "store" },
      ],
    });
    pass.setPipeline(pipeline);
    pass.setBindGroup(
      0,
      device.createBindGroup({
        layout: pipeline.getBindGroupLayout(0),
        entries: [
          { binding: 0, resource: view(level - 1) },
          { binding: 1, resource: sampler },
        ],
      })
    );
    pass.draw(3);
    pass.end();
  }
  device.queue.submit([encoder.finish()]);
};
