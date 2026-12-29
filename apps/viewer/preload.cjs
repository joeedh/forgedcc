const {contextBridge, ipcRenderer, webUtils} = require('electron')

contextBridge.exposeInMainWorld('forge', {
  initial: () => ipcRenderer.invoke('initial'),
  choose: () => ipcRenderer.invoke('choose'),
  open: (path) => ipcRenderer.invoke('open', path),
  render: (request) => ipcRenderer.invoke('render', request),
  pathOf: (file) => webUtils.getPathForFile(file),
})
