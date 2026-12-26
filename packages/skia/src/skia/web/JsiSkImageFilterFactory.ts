import type {
  ColorChannel,
  ImageFilterFactory,
  SkColor,
  SkColorFilter,
  SkImageFilter,
  BlendMode,
  SkRect,
  SkRuntimeShaderBuilder,
  SkShader,
  TileMode,
  FilterMode,
  MipmapMode,
  SkImage,
  SkMatrix,
  SkPicture,
  SkPoint3,
} from "../types";

import type { WebContext } from "./Host";
import { Host, HostObject, toBlendMode } from "./Host";
import { JsiSkImageFilter } from "./JsiSkImageFilter";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkRect } from "./JsiSkRect";
import { JsiSkRuntimeShaderBuilder } from "./JsiSkRuntimeShaderBuilder";

type Input = SkImageFilter | null | undefined;

// Lights of sk_image_filter_lighting.
const Distant = 0;
const Point = 1;
const Spot = 2;

export class JsiSkImageFilterFactory
  extends Host
  implements ImageFilterFactory
{
  constructor(ctx: WebContext) {
    super(ctx);
  }

  private get m() {
    return this.ctx.module;
  }

  private filter(pointer: number) {
    return new JsiSkImageFilter(this.ctx, pointer);
  }

  /** Resets the scratch memory: call it first. */
  private begin() {
    this.ctx.scratch.reset();
  }

  private rect(rect: SkRect) {
    return this.ctx.scratch.floats(JsiSkRect.fromValue(rect));
  }

  private crop(rect: SkRect | null | undefined) {
    return rect ? this.rect(rect) : 0;
  }

  private color(color: SkColor) {
    return this.ctx.scratch.floats(color);
  }

  private builder(builder: SkRuntimeShaderBuilder) {
    if (!(builder instanceof JsiSkRuntimeShaderBuilder)) {
      throw new Error("Expected a RuntimeShaderBuilder of the web API.");
    }
    return {
      effect: builder.effectPointer,
      uniforms: this.ctx.scratch.floats(builder.uniforms),
    };
  }

  private lighting(
    light: number,
    specular: boolean,
    geometry: number[],
    lightColor: SkColor,
    surfaceScale: number,
    k: number,
    shininess: number,
    input: Input,
    cropRect: SkRect | null | undefined
  ) {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_lighting(
        light,
        specular ? 1 : 0,
        this.ctx.scratch.floats(geometry),
        this.color(lightColor),
        surfaceScale,
        k,
        shininess,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeOffset(dx: number, dy: number, input?: Input, cropRect?: SkRect | null) {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_offset_rn(
        dx,
        dy,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeDisplacementMap(
    channelX: ColorChannel,
    channelY: ColorChannel,
    scale: number,
    in1: SkImageFilter,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_displacement_map_rn(
        channelX,
        channelY,
        scale,
        HostObject.fromValue(in1),
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeShader(
    shader: SkShader,
    dither?: boolean,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_shader_rn(
        HostObject.fromValue(shader),
        dither ? 1 : 0,
        this.crop(cropRect)
      )
    );
  }

  MakeBlur(
    sigmaX: number,
    sigmaY: number,
    mode: TileMode,
    input?: Input,
    cropRect?: SkRect | null
  ) {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_blur_rn(
        sigmaX,
        sigmaY,
        mode,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeColorFilter(
    colorFilter: SkColorFilter,
    input?: Input,
    cropRect?: SkRect | null
  ) {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_color_filter_rn(
        HostObject.fromValue(colorFilter),
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeCompose(outer: SkImageFilter | null, inner: SkImageFilter | null) {
    return this.filter(
      this.m._sk_image_filter_compose_rn(
        HostObject.fromValueOrNull(outer),
        HostObject.fromValueOrNull(inner)
      )
    );
  }

  MakeDropShadow(
    dx: number,
    dy: number,
    sigmaX: number,
    sigmaY: number,
    color: SkColor,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_drop_shadow_rn(
        dx,
        dy,
        sigmaX,
        sigmaY,
        this.color(color),
        0,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeDropShadowOnly(
    dx: number,
    dy: number,
    sigmaX: number,
    sigmaY: number,
    color: SkColor,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_drop_shadow_rn(
        dx,
        dy,
        sigmaX,
        sigmaY,
        this.color(color),
        1,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeErode(
    rx: number,
    ry: number,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_morphology_rn(
        1,
        rx,
        ry,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeDilate(
    rx: number,
    ry: number,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_morphology_rn(
        0,
        rx,
        ry,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeBlend(
    mode: BlendMode,
    background: SkImageFilter,
    foreground?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_blend_rn(
        toBlendMode(mode),
        HostObject.fromValue(background),
        HostObject.fromValueOrNull(foreground),
        this.crop(cropRect)
      )
    );
  }

  MakeRuntimeShader(
    builder: SkRuntimeShaderBuilder,
    childShaderName: string | null,
    input?: Input
  ) {
    this.begin();
    const { effect, uniforms } = this.builder(builder);
    return this.filter(
      this.m._sk_runtime_effect_image_filter(
        effect,
        uniforms,
        this.ctx.scratch.text(childShaderName ?? ""),
        HostObject.fromValueOrNull(input)
      )
    );
  }

  MakeRuntimeShaderWithChildren(
    builder: SkRuntimeShaderBuilder,
    sampleRadius: number,
    childShaderNames: string[],
    inputs: Array<SkImageFilter | null>
  ): SkImageFilter {
    if (childShaderNames.length !== inputs.length) {
      throw new Error(
        "MakeRuntimeShaderWithChildren: childShaderNames and inputs must have the same length"
      );
    }
    this.begin();
    const { scratch } = this.ctx;
    const { effect, uniforms } = this.builder(builder);
    const names = scratch.uint32s(
      childShaderNames.map((name) => scratch.text(name))
    );
    const filters = scratch.uint32s(
      inputs.map((input) => HostObject.fromValueOrNull(input))
    );
    return this.filter(
      this.m._sk_runtime_effect_image_filter_children(
        effect,
        uniforms,
        sampleRadius,
        names,
        filters,
        inputs.length
      )
    );
  }

  MakeArithmetic(
    k1: number,
    k2: number,
    k3: number,
    k4: number,
    enforcePMColor: boolean,
    background?: Input,
    foreground?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_arithmetic(
        k1,
        k2,
        k3,
        k4,
        enforcePMColor ? 1 : 0,
        HostObject.fromValueOrNull(background),
        HostObject.fromValueOrNull(foreground),
        this.crop(cropRect)
      )
    );
  }

  MakeCrop(
    rect: SkRect,
    tileMode?: TileMode | null,
    input?: Input
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_crop(
        this.rect(rect),
        // Decal by default.
        tileMode ?? 3,
        HostObject.fromValueOrNull(input)
      )
    );
  }

  MakeEmpty(): SkImageFilter {
    return this.filter(this.m._sk_image_filter_empty());
  }

  MakeImage(
    image: SkImage,
    srcRect?: SkRect | null,
    dstRect?: SkRect | null,
    filterMode?: FilterMode,
    mipmap?: MipmapMode
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_image(
        HostObject.fromValue(image),
        this.crop(srcRect),
        this.crop(dstRect),
        filterMode ?? 0,
        mipmap ?? 0
      )
    );
  }

  MakeMagnifier(
    lensBounds: SkRect,
    zoomAmount: number,
    inset: number,
    filterMode?: FilterMode,
    mipmap?: MipmapMode,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_magnifier(
        this.rect(lensBounds),
        zoomAmount,
        inset,
        filterMode ?? 0,
        mipmap ?? 0,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeMatrixConvolution(
    kernelSizeX: number,
    kernelSizeY: number,
    kernel: number[],
    gain: number,
    bias: number,
    kernelOffsetX: number,
    kernelOffsetY: number,
    tileMode: TileMode,
    convolveAlpha: boolean,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    // Skia reads kernelSizeX * kernelSizeY numbers.
    const values = new Float32Array(Math.max(0, kernelSizeX * kernelSizeY));
    values.set(kernel.slice(0, values.length));
    return this.filter(
      this.m._sk_image_filter_matrix_convolution(
        kernelSizeX,
        kernelSizeY,
        this.ctx.scratch.floats(values),
        gain,
        bias,
        kernelOffsetX,
        kernelOffsetY,
        tileMode,
        convolveAlpha ? 1 : 0,
        HostObject.fromValueOrNull(input),
        this.crop(cropRect)
      )
    );
  }

  MakeMatrixTransform(
    matrix: SkMatrix,
    filterMode?: FilterMode,
    mipmap?: MipmapMode,
    input?: Input
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_matrix_transform_rn(
        this.ctx.scratch.floats(JsiSkMatrix.fromValue(matrix)),
        filterMode ?? 0,
        mipmap ?? 0,
        HostObject.fromValueOrNull(input)
      )
    );
  }

  MakeMerge(
    filters: Array<SkImageFilter | null>,
    cropRect?: SkRect | null
  ): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_merge(
        this.ctx.scratch.uint32s(
          filters.map((filter) => HostObject.fromValueOrNull(filter))
        ),
        filters.length,
        this.crop(cropRect)
      )
    );
  }

  MakePicture(picture: SkPicture, targetRect?: SkRect | null): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_picture(
        HostObject.fromValue(picture),
        this.crop(targetRect)
      )
    );
  }

  MakeTile(src: SkRect, dst: SkRect, input?: Input): SkImageFilter {
    this.begin();
    return this.filter(
      this.m._sk_image_filter_tile(
        this.rect(src),
        this.rect(dst),
        HostObject.fromValueOrNull(input)
      )
    );
  }

  MakeDistantLitDiffuse(
    direction: SkPoint3,
    lightColor: SkColor,
    surfaceScale: number,
    kd: number,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    return this.lighting(
      Distant,
      false,
      [direction.x, direction.y, direction.z],
      lightColor,
      surfaceScale,
      kd,
      0,
      input,
      cropRect
    );
  }

  MakePointLitDiffuse(
    location: SkPoint3,
    lightColor: SkColor,
    surfaceScale: number,
    kd: number,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    return this.lighting(
      Point,
      false,
      [location.x, location.y, location.z],
      lightColor,
      surfaceScale,
      kd,
      0,
      input,
      cropRect
    );
  }

  MakeSpotLitDiffuse(
    location: SkPoint3,
    target: SkPoint3,
    falloffExponent: number,
    cutoffAngle: number,
    lightColor: SkColor,
    surfaceScale: number,
    kd: number,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    return this.lighting(
      Spot,
      false,
      [
        location.x,
        location.y,
        location.z,
        target.x,
        target.y,
        target.z,
        falloffExponent,
        cutoffAngle,
      ],
      lightColor,
      surfaceScale,
      kd,
      0,
      input,
      cropRect
    );
  }

  MakeDistantLitSpecular(
    direction: SkPoint3,
    lightColor: SkColor,
    surfaceScale: number,
    ks: number,
    shininess: number,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    return this.lighting(
      Distant,
      true,
      [direction.x, direction.y, direction.z],
      lightColor,
      surfaceScale,
      ks,
      shininess,
      input,
      cropRect
    );
  }

  MakePointLitSpecular(
    location: SkPoint3,
    lightColor: SkColor,
    surfaceScale: number,
    ks: number,
    shininess: number,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    return this.lighting(
      Point,
      true,
      [location.x, location.y, location.z],
      lightColor,
      surfaceScale,
      ks,
      shininess,
      input,
      cropRect
    );
  }

  MakeSpotLitSpecular(
    location: SkPoint3,
    target: SkPoint3,
    falloffExponent: number,
    cutoffAngle: number,
    lightColor: SkColor,
    surfaceScale: number,
    ks: number,
    shininess: number,
    input?: Input,
    cropRect?: SkRect | null
  ): SkImageFilter {
    return this.lighting(
      Spot,
      true,
      [
        location.x,
        location.y,
        location.z,
        target.x,
        target.y,
        target.z,
        falloffExponent,
        cutoffAngle,
      ],
      lightColor,
      surfaceScale,
      ks,
      shininess,
      input,
      cropRect
    );
  }
}
