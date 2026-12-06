// Fjordpulse - bridge between the window and the app. Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
const { contextBridge, ipcRenderer } = require('electron');

contextBridge.exposeInMainWorld('fjordpulse', {
  api: (route, body) => ipcRenderer.invoke('api', route, body),
  onUpdateProgress: (cb) => ipcRenderer.on('update:progress', (_e, f) => cb(f)),
});
