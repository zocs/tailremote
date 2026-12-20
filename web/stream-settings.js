import { resolveOfferMaxSize } from './display-mode.js';

export const STREAM_RESOLUTIONS = ['auto', '720p', '1080p', '1440p', 'native'];
export const STREAM_FPS = [30, 60, 90, 120];

export function normalizeStreamPreferences(raw = {}) {
  return {
    resolution: STREAM_RESOLUTIONS.includes(raw.resolution) ? raw.resolution : 'auto',
    fpsLimit: STREAM_FPS.includes(Number(raw.fpsLimit)) ? Number(raw.fpsLimit) : 'auto',
    maxBitrateMbps: Number.isInteger(raw.maxBitrateMbps) && raw.maxBitrateMbps >= 1 && raw.maxBitrateMbps <= 50
      ? raw.maxBitrateMbps : null,
    viewOnly: raw.viewOnly === true,
  };
}

export function streamSize(prefs, display, touchViewer = false) {
  const { resolution } = normalizeStreamPreferences(prefs);
  if (resolution === 'native') return { maxWidth: null, maxHeight: null };
  if (resolution === 'auto') {
    return resolveOfferMaxSize(touchViewer, display, Boolean(prefs.dataSaver))
      || { maxWidth: null, maxHeight: null };
  }
  const height = Number(resolution.slice(0, -1));
  const width = Math.round(height * 16 / 9 / 2) * 2;
  const portrait = Number(display?.pixelHeight || display?.height) > Number(display?.pixelWidth || display?.width);
  return portrait ? { maxWidth: height, maxHeight: width } : { maxWidth: width, maxHeight: height };
}

export function streamSettings(prefs, display, touchViewer, autoFps = 60) {
  const normalized = normalizeStreamPreferences(prefs);
  const fps = normalized.fpsLimit === 'auto'
    ? (prefs.dataSaver ? Math.min(30, autoFps) : autoFps)
    : Math.min(normalized.fpsLimit, autoFps);
  return {
    fps,
    updateBitrate: true,
    maxBitrateMbps: normalized.maxBitrateMbps ?? (prefs.dataSaver ? 3 : null),
    ...streamSize(prefs, display, touchViewer),
  };
}
