/* eslint-disable @typescript-eslint/no-explicit-any */
import { isSharedValue } from "./utils";

/**
 * The props of a node, compared by what they contain: a component that renders
 * again makes the `transform={[{ translateX: 10 }]}` or the `rect={rect(...)}`
 * of its nodes again, most of the time with the same values.
 *
 * A node keeps a copy of the small arrays and plain objects it was given (see
 * copyProps), and compares the next ones with it (see sameProps). Comparing
 * with the originals would miss the ones an app changes in place and then
 * copies: `points[0].x = 10; setPoints([...points])`.
 */

// Beyond these an array or an object is neither copied nor compared: only the
// same one is the same.
const MAX_LENGTH = 64;
const MAX_DEPTH = 3;

const isPlain = (value: any) =>
  Object.getPrototypeOf(value) === Object.prototype && !isSharedValue(value);

const copyValue = (value: any, depth: number): any => {
  if (typeof value !== "object" || value === null || depth > MAX_DEPTH) {
    return value;
  }
  if (Array.isArray(value)) {
    return value.length > MAX_LENGTH
      ? value
      : value.map((item) => copyValue(item, depth + 1));
  }
  if (!isPlain(value)) {
    return value;
  }
  const copy: Record<string, unknown> = {};
  for (const key in value) {
    copy[key] = copyValue(value[key], depth + 1);
  }
  return copy;
};

// Rects, points and rounded rects compare natively, in one call. A rect that
// was ever changed in place, or an object that was disposed of, equals nothing.
// Nothing else does: a path that equals another one may be disposed of before
// it, while the node would still hold it.
const sameHostObject = (a: any, b: any) => {
  const name = a.__typename__;
  return (
    (name === "Rect" || name === "Point" || name === "RRect") &&
    b.__typename__ === name &&
    a.equals(b)
  );
};

const sameValue = (a: any, b: any, depth: number): boolean => {
  if (typeof a !== "object" || typeof b !== "object" || !a || !b) {
    return a === b;
  }
  // The object of a prop itself is the same one until the app makes another.
  // Inside of an array or an object made again, it may have been changed.
  if (a === b && (depth === 0 || isSharedValue(a))) {
    return true;
  }
  if (depth > MAX_DEPTH) {
    return false;
  }
  if (Array.isArray(a)) {
    if (!Array.isArray(b) || a.length !== b.length || a.length > MAX_LENGTH) {
      return false;
    }
    for (let i = 0; i < a.length; i++) {
      if (!sameValue(a[i], b[i], depth + 1)) {
        return false;
      }
    }
    return true;
  }
  if (!isPlain(a)) {
    return !Array.isArray(b) && !isPlain(b) && sameHostObject(a, b);
  }
  return !Array.isArray(b) && isPlain(b) && sameObject(a, b, depth + 1);
};

const sameObject = (a: any, b: any, depth: number): boolean => {
  let count = 0;
  for (const key in a) {
    if (key === "children" && depth === 0) {
      continue;
    }
    if (!(key in b) || !sameValue(a[key], b[key], depth)) {
      return false;
    }
    count++;
  }
  for (const key in b) {
    if (key !== "children" || depth !== 0) {
      count--;
    }
  }
  return count === 0;
};

/** The props a node keeps, without its children. */
export const copyProps = (props: object): object => {
  const copy: Record<string, unknown> = {};
  for (const key in props) {
    if (key !== "children") {
      copy[key] = copyValue((props as any)[key], 0);
    }
  }
  return copy;
};

/** Whether a node that keeps `kept` (see copyProps) draws the same with `next`. */
export const sameProps = (kept: object, next: object): boolean =>
  sameObject(kept, next, 0);
