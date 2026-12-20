const memory = new Map();

export function readStorage(key) {
  try { return localStorage.getItem(key) ?? memory.get(key) ?? null; }
  catch { return memory.get(key) ?? null; }
}

export function writeStorage(key, value) {
  memory.set(key, String(value));
  try { localStorage.setItem(key, String(value)); } catch {}
}
