export function canControl(session) {
  return Boolean(session && !session.viewOnly);
}

export function applySessionAccess(session, viewOnly, { releaseInput, resetTransfer, onChange } = {}) {
  if (!session) return;
  if (viewOnly && !session.viewOnly) {
    releaseInput?.();
    session.sendInput?.cancelPending?.();
    resetTransfer?.();
  }
  session.viewOnly = Boolean(viewOnly);
  onChange?.(session.viewOnly);
}
