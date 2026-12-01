export const MOVE_TOLERANCE_PX = 12;

export interface IHoldBounds {
  left: number;
  right: number;
  top: number;
  bottom: number;
}

export type HoldInputSource = "pointer" | "keyboard" | null;

export function isWithinHoldBounds(
  clientX: number,
  clientY: number,
  bounds: IHoldBounds,
  tolerancePx = MOVE_TOLERANCE_PX,
): boolean {
  return (
    clientX >= bounds.left - tolerancePx &&
    clientX <= bounds.right + tolerancePx &&
    clientY >= bounds.top - tolerancePx &&
    clientY <= bounds.bottom + tolerancePx
  );
}

export function isPrimaryMouseOrPointerDown(button: number, isPrimary?: boolean): boolean {
  return button === 0 && isPrimary !== false;
}

export function shouldStartHold(
  currentInput: HoldInputSource,
  completed: boolean,
  button: number,
  isPrimary?: boolean,
): boolean {
  if (currentInput !== null || completed) return false;
  return isPrimaryMouseOrPointerDown(button, isPrimary);
}
