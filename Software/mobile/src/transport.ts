import { CapacitorHttp } from '@capacitor/core';
import type { Transport } from './client';

// Native HTTP on purpose: the mask sends no CORS headers and speaks plain http, so
// a fetch() from the app's https://localhost page would be blocked.
export const nativeTransport: Transport = async (method, url, form, timeoutMs) => {
  const r = await CapacitorHttp.request({
    method, url,
    headers: form ? { 'Content-Type': 'application/x-www-form-urlencoded' } : {},
    data: form ? new URLSearchParams(form).toString() : undefined,
    connectTimeout: timeoutMs, readTimeout: timeoutMs,
    responseType: 'text',
  });
  // The plugin parses JSON replies by content type even when text is requested.
  return { status: r.status, body: typeof r.data === 'string' ? r.data : JSON.stringify(r.data ?? '') };
};
