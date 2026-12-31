const {contextBridge, ipcRenderer, webUtils} = require('electron')

contextBridge.exposeInMainWorld('forge', {
  initial: () => ipcRenderer.invoke('initial'),
  choose: () => ipcRenderer.invoke('choose'),
  open: (path) => ipcRenderer.invoke('open', path),
  render: (request) => ipcRenderer.invoke('render', request),
  current: (byPerson) => ipcRenderer.invoke('current', byPerson),
  server: () => ipcRenderer.invoke('server'),
  onServer: (run) => ipcRenderer.on('server', (event, server) => run(server)),
  onChanged: (run) => ipcRenderer.on('changed', () => run()),
  onShot: (run) => ipcRenderer.on('shot', (event, aspect) => run(aspect)),
  pathOf: (file) => webUtils.getPathForFile(file),
})
