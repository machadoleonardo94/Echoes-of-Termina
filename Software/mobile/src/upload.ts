import { registerPlugin, type PluginListenerHandle } from '@capacitor/core';

// Native half: android/.../MaskUploadPlugin.java. It streams from the phone's storage
// to the socket, so a long song never sits in the web view's memory.
export interface PickedFile { uri: string; name: string; size: number }
export interface Progress { sent: number; total: number }

interface MaskUploadPlugin {
  pick(): Promise<{ files: PickedFile[] }>;
  upload(options: { url: string; uri: string; name: string; size: number }): Promise<{ status: number; body: string }>;
  cancel(): Promise<void>;
  addListener(event: 'progress', listener: (p: Progress) => void): Promise<PluginListenerHandle>;
}

export const MaskUpload = registerPlugin<MaskUploadPlugin>('MaskUpload');
