"use client";

import { buttonVariants } from "fumadocs-ui/components/ui/button";
import { useCopyButton } from "fumadocs-ui/utils/use-copy-button";

interface CopyPromptProps {
  /** What the button copies. */
  prompt: string;
}

/** A button that copies a prompt for a coding agent. */
export function CopyPrompt({ prompt }: CopyPromptProps) {
  const [copied, onCopy] = useCopyButton(() =>
    navigator.clipboard.writeText(prompt)
  );
  return (
    <button
      type="button"
      className={buttonVariants({
        color: "primary",
        className: "not-prose cursor-pointer px-4",
      })}
      onClick={onCopy}
    >
      <span aria-live="polite">{copied ? "Copied" : "Copy the prompt"}</span>
    </button>
  );
}
