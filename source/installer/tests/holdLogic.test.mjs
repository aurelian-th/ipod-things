import assert from "node:assert/strict";
import { test } from "node:test";
import {
  isPrimaryMouseOrPointerDown,
  isWithinHoldBounds,
  MOVE_TOLERANCE_PX,
  shouldStartHold,
} from "../src/lib/holdLogic.ts";

test("hold bounds allow small movement jitter and cancel outside tolerance", () => {
  const bounds = { left: 100, right: 300, top: 400, bottom: 448 };

  assert.equal(isWithinHoldBounds(200, 424, bounds), true);
  assert.equal(isWithinHoldBounds(bounds.left - MOVE_TOLERANCE_PX, bounds.top, bounds), true);
  assert.equal(isWithinHoldBounds(bounds.right + MOVE_TOLERANCE_PX, bounds.bottom, bounds), true);

  assert.equal(isWithinHoldBounds(bounds.left - MOVE_TOLERANCE_PX - 1, 424, bounds), false);
  assert.equal(isWithinHoldBounds(bounds.right + MOVE_TOLERANCE_PX + 1, 424, bounds), false);
  assert.equal(isWithinHoldBounds(200, bounds.top - MOVE_TOLERANCE_PX - 1, bounds), false);
  assert.equal(isWithinHoldBounds(200, bounds.bottom + MOVE_TOLERANCE_PX + 1, bounds), false);
});

test("primary button and hold deduplication reject non-primary or active/completed holds", () => {
  assert.equal(isPrimaryMouseOrPointerDown(0), true);
  assert.equal(isPrimaryMouseOrPointerDown(0, true), true);
  assert.equal(isPrimaryMouseOrPointerDown(0, false), false);
  assert.equal(isPrimaryMouseOrPointerDown(2, true), false);

  assert.equal(shouldStartHold(null, false, 0, true), true);
  assert.equal(shouldStartHold(null, false, 0), true);
  assert.equal(shouldStartHold("pointer", false, 0), false);
  assert.equal(shouldStartHold("keyboard", false, 0), false);
  assert.equal(shouldStartHold(null, true, 0), false);
  assert.equal(shouldStartHold(null, false, 2), false);
});
