// React Native 0.88 no longer ships types for deep imports. The spec keeps
// importing WithDefault from this path: the codegen of React Native 0.79 (our
// floor) matches the bare WithDefault name and can't read the qualified
// CodegenTypes.WithDefault that newer versions export from "react-native".
declare module "react-native/Libraries/Types/CodegenTypes" {
  import type { NativeSyntheticEvent } from "react-native";

  export type WithDefault<
    Type extends number | boolean | string | ReadonlyArray<string>,
    Value extends Type | string | undefined | null,
  > = Type | undefined | null;
  // As WithDefault, for the spec's Double and DirectEventHandler.
  export type Double = number;
  export type DirectEventHandler<T> = (
    event: NativeSyntheticEvent<T>
  ) => void | Promise<void>;
}
