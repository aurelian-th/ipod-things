import { motion, useMotionValue, useReducedMotion } from "framer-motion";
import React from "react";
import { isWithinHoldBounds, shouldStartHold } from "../../lib/holdLogic";
import { Button } from "./Button";

interface IHoldButtonProps {
  onComplete: () => void;
  duration?: number;
  describedBy?: string;
}

const HoldButton: React.FC<IHoldButtonProps> = ({ onComplete, duration = 3, describedBy }) => {
  const progress = useMotionValue(0);
  const reducedMotion = useReducedMotion();
  const timerRef = React.useRef<number | null>(null);
  const rafRef = React.useRef<number | null>(null);
  const resetTimerRef = React.useRef<number | null>(null);
  const buttonElRef = React.useRef<HTMLElement | null>(null);
  const pointerCleanupRef = React.useRef<(() => void) | null>(null);
  const startedAtRef = React.useRef<number>(0);
  const inputRef = React.useRef<"pointer" | "keyboard" | null>(null);
  const completedRef = React.useRef(false);
  const [holding, setHolding] = React.useState(false);
  const labelId = React.useId();

  const detachPointerListeners = React.useCallback(() => {
    if (pointerCleanupRef.current) {
      pointerCleanupRef.current();
      pointerCleanupRef.current = null;
    }
  }, []);

  const clearTimers = React.useCallback(() => {
    if (timerRef.current !== null) {
      window.clearTimeout(timerRef.current);
      timerRef.current = null;
    }
    if (rafRef.current !== null) {
      window.cancelAnimationFrame(rafRef.current);
      rafRef.current = null;
    }
    if (resetTimerRef.current !== null) {
      window.clearTimeout(resetTimerRef.current);
      resetTimerRef.current = null;
    }
  }, []);

  const cancel = React.useCallback(() => {
    if (completedRef.current || !inputRef.current) return;
    detachPointerListeners();
    clearTimers();
    inputRef.current = null;
    buttonElRef.current = null;
    setHolding(false);
    const startVal = progress.get();
    const fadeMs = reducedMotion ? 100 : 300;
    const fadeStart = performance.now();
    const stepReset = (now: number) => {
      const t = Math.min(1, (now - fadeStart) / fadeMs);
      progress.set(startVal * (1 - t));
      if (t < 1 && !inputRef.current && !completedRef.current) {
        rafRef.current = window.requestAnimationFrame(stepReset);
      } else {
        rafRef.current = null;
      }
    };
    rafRef.current = window.requestAnimationFrame(stepReset);
  }, [clearTimers, detachPointerListeners, progress, reducedMotion]);

  React.useEffect(() => {
    const onVisibilityChange = () => {
      if (document.hidden) cancel();
    };
    window.addEventListener("blur", cancel);
    document.addEventListener("visibilitychange", onVisibilityChange);
    return () => {
      detachPointerListeners();
      clearTimers();
      window.removeEventListener("blur", cancel);
      document.removeEventListener("visibilitychange", onVisibilityChange);
    };
  }, [cancel, clearTimers, detachPointerListeners]);

  const attachPointerListeners = React.useCallback(() => {
    detachPointerListeners();
    const handleMove = (clientX: number, clientY: number) => {
      if (inputRef.current !== "pointer" || !buttonElRef.current) return;
      const bounds = buttonElRef.current.getBoundingClientRect();
      if (!isWithinHoldBounds(clientX, clientY, bounds)) {
        cancel();
      }
    };
    const onPointerMove = (event: PointerEvent) => handleMove(event.clientX, event.clientY);
    const onMouseMove = (event: MouseEvent) => handleMove(event.clientX, event.clientY);
    const onRelease = () => {
      if (inputRef.current === "pointer") cancel();
    };

    // Track pointer/mouse synchronously on window instead of setPointerCapture
    // because Intel macOS WKWebView drops pointer capture mid-hold.
    window.addEventListener("pointermove", onPointerMove);
    window.addEventListener("mousemove", onMouseMove);
    window.addEventListener("pointerup", onRelease);
    window.addEventListener("pointercancel", onRelease);
    window.addEventListener("mouseup", onRelease);
    pointerCleanupRef.current = () => {
      window.removeEventListener("pointermove", onPointerMove);
      window.removeEventListener("mousemove", onMouseMove);
      window.removeEventListener("pointerup", onRelease);
      window.removeEventListener("pointercancel", onRelease);
      window.removeEventListener("mouseup", onRelease);
    };
  }, [cancel, detachPointerListeners]);

  const start = (input: "pointer" | "keyboard") => {
    if (inputRef.current || completedRef.current) return;
    clearTimers();
    inputRef.current = input;
    setHolding(true);
    const durationMs = Math.max(100, duration * 1000);
    startedAtRef.current = performance.now();

    const tick = (now: number) => {
      if (!inputRef.current || completedRef.current) return;
      const ratio = Math.min(1, (now - startedAtRef.current) / durationMs);
      progress.set(ratio);
      if (ratio < 1) {
        rafRef.current = window.requestAnimationFrame(tick);
      }
    };
    rafRef.current = window.requestAnimationFrame(tick);

    timerRef.current = window.setTimeout(() => {
      if (!inputRef.current || document.hidden) {
        cancel();
        return;
      }
      detachPointerListeners();
      clearTimers();
      progress.set(1);
      completedRef.current = true;
      inputRef.current = null;
      buttonElRef.current = null;
      setHolding(false);
      onComplete();
    }, durationMs);
  };

  const beginPointerHold = (target: HTMLElement, button: number, isPrimary?: boolean) => {
    if (!shouldStartHold(inputRef.current, completedRef.current, button, isPrimary)) return;
    buttonElRef.current = target;
    attachPointerListeners();
    start("pointer");
  };

  return (
    <Button.Root
      intent="danger"
      className="w-52 select-none touch-none [-webkit-touch-callout:none] [-webkit-user-select:none]"
      draggable={false}
      aria-labelledby={labelId}
      aria-describedby={describedBy}
      data-holding={holding || undefined}
      onClick={(event) => event.preventDefault()}
      onDragStart={(event) => event.preventDefault()}
      onContextMenu={(event) => {
        event.preventDefault();
        cancel();
      }}
      onPointerDown={(event) => {
        beginPointerHold(event.currentTarget, event.button, event.isPrimary);
      }}
      onMouseDown={(event) => {
        beginPointerHold(event.currentTarget, event.button);
      }}
      onBlur={() => {
        if (inputRef.current === "keyboard") cancel();
      }}
      onKeyDown={(event) => {
        if (event.key === "Escape") cancel();
        if (event.key !== " " && event.key !== "Enter") return;
        event.preventDefault();
        if (!event.repeat) start("keyboard");
      }}
      onKeyUp={(event) => {
        if (event.key !== " " && event.key !== "Enter") return;
        event.preventDefault();
        if (inputRef.current === "keyboard") cancel();
      }}
    >
      <motion.span
        className="pointer-events-none absolute inset-0 z-10 origin-left bg-[#601815]/35"
        style={{ scaleX: progress }}
        aria-hidden="true"
      />
      <Button.Label id={labelId}>{holding ? "Keep holding…" : "I understand"}</Button.Label>
    </Button.Root>
  );
};

export { HoldButton };
