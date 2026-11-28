(() => {
  const runtime = window.OneKVMPluginUI.v1
  const { computed, defineComponent, h, nextTick, onBeforeUnmount, onMounted, ref, watch } = runtime.vue
  const { NAlert, NButton, NInputNumber, NSwitch } = runtime.naive
  const labels = runtime.i18n.createMessages({
    default: {
      title: 'Minecraft',
      description: 'Lightweight Minecraft 1.8–1.12.2 server. Connect to this device on the listen port. Keep the view distance low.',
      enabled: 'Minecraft server',
      port: 'Listen port',
      players: 'Max players',
      view: 'View distance',
      auth: 'Online mode',
      status: 'Check status',
      checking: 'Checking…',
      listening: 'Listening',
      stopped: 'Not listening',
      readOnly: 'Userdata is read-only. Minecraft needs write access to save worlds.',
      hint: 'Use a 1.12.2 (or 1.8–1.12.2) client.',
      logTitle: 'Server log',
      logLive: 'Live',
      logOffline: 'Disconnected',
      logEmpty: 'Waiting for server output…',
    },
    zh: {
      title: 'Minecraft',
      description: '轻量 Minecraft 1.8–1.12.2 服务器。用监听端口连接本机。请把视距调低。',
      enabled: 'Minecraft 服务器',
      port: '监听端口',
      players: '最大玩家数',
      view: '视距',
      auth: '正版验证',
      status: '检查状态',
      checking: '正在检查…',
      listening: '正在监听',
      stopped: '未监听',
      readOnly: '用户数据当前为只读。Minecraft 需要写入权限才能保存世界。',
      hint: '请使用 1.12.2（或 1.8–1.12.2）客户端。',
      logTitle: '服务器日志',
      logLive: '实时',
      logOffline: '未连接',
      logEmpty: '等待服务器输出…',
    },
    'zh-TW': {
      title: 'Minecraft',
      description: '輕量 Minecraft 1.8–1.12.2 伺服器。用監聽連接埠連到本機。請把視距調低。',
      enabled: 'Minecraft 伺服器',
      port: '監聽連接埠',
      players: '最大玩家數',
      view: '視距',
      auth: '正版驗證',
      status: '檢查狀態',
      checking: '正在檢查…',
      listening: '正在監聽',
      stopped: '未監聽',
      readOnly: '使用者資料目前為唯讀。Minecraft 需要寫入權限才能儲存世界。',
      hint: '請使用 1.12.2（或 1.8–1.12.2）用戶端。',
      logTitle: '伺服器日誌',
      logLive: '即時',
      logOffline: '未連線',
      logEmpty: '等待伺服器輸出…',
    },
  })

  const Page = defineComponent({
    name: 'MinecraftCuberitePage',
    props: { host: { type: Object, required: true } },
    setup(props) {
      const initial = props.host.extension.value.settings
      const serviceEnabled = ref(initial.service_enabled !== false)
      const listenPort = ref(Number(initial.listen_port || 25565))
      const maxPlayers = ref(Number(initial.max_players || 2))
      const viewDistance = ref(Number(initial.view_distance || 4))
      const authenticate = ref(initial.authenticate === true)
      const saved = ref(JSON.stringify([
        serviceEnabled.value, listenPort.value, maxPlayers.value,
        viewDistance.value, authenticate.value,
      ]))
      const busy = ref(false)
      const result = ref('')
      const error = ref('')
      const logLines = ref([])
      const logLive = ref(false)
      const logBox = ref(null)
      let socket = null
      let reconnectTimer = 0

      function logURL() {
        const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:'
        return `${protocol}//${window.location.host}/api/plugins/minecraft-cuberite/log`
      }

      function closeLog() {
        if (reconnectTimer) {
          window.clearTimeout(reconnectTimer)
          reconnectTimer = 0
        }
        if (socket) {
          socket.onopen = null
          socket.onclose = null
          socket.onmessage = null
          socket.close()
          socket = null
        }
        logLive.value = false
      }

      function appendLog(text) {
        const parts = String(text || '').replace(/\r/g, '').split('\n')
        const next = logLines.value.slice()
        for (const part of parts) {
          if (part === '') continue
          next.push(part)
        }
        if (next.length > 500) next.splice(0, next.length - 500)
        logLines.value = next
        nextTick(() => {
          const node = logBox.value
          if (node) node.scrollTop = node.scrollHeight
        })
      }

      function connectLog() {
        closeLog()
        if (props.host.extension.value.enabled !== true) return
        const ws = new WebSocket(logURL())
        socket = ws
        ws.onopen = () => { logLive.value = true }
        ws.onmessage = (event) => {
          if (typeof event.data === 'string') appendLog(event.data)
        }
        ws.onclose = () => {
          logLive.value = false
          socket = null
          if (props.host.extension.value.enabled !== true) return
          reconnectTimer = window.setTimeout(connectLog, 1500)
        }
        ws.onerror = () => { try { ws.close() } catch (_) { /* ignore */ } }
      }
      const snapshot = () => JSON.stringify([
        serviceEnabled.value, listenPort.value, maxPlayers.value,
        viewDistance.value, authenticate.value,
      ])
      const dirty = computed(() => snapshot() !== saved.value)
      const valid = computed(() =>
        Number.isInteger(listenPort.value) && listenPort.value >= 1024 && listenPort.value <= 65535 &&
        Number.isInteger(maxPlayers.value) && maxPlayers.value >= 1 && maxPlayers.value <= 4 &&
        Number.isInteger(viewDistance.value) && viewDistance.value >= 2 && viewDistance.value <= 8)
      const unregister = props.host.registerSettings({
        dirty,
        valid,
        collect: () => ({
          service_enabled: serviceEnabled.value,
          listen_port: listenPort.value,
          max_players: maxPlayers.value,
          view_distance: viewDistance.value,
          authenticate: authenticate.value,
        }),
        reset: (settings) => {
          serviceEnabled.value = settings.service_enabled !== false
          listenPort.value = Number(settings.listen_port || 25565)
          maxPlayers.value = Number(settings.max_players || 2)
          viewDistance.value = Number(settings.view_distance || 4)
          authenticate.value = settings.authenticate === true
          saved.value = snapshot()
          error.value = ''
        },
      })
      const unwatch = watch(() => props.host.extension.value.enabled, connectLog)
      onMounted(connectLog)
      onBeforeUnmount(() => {
        unwatch()
        closeLog()
        unregister()
      })

      async function status() {
        busy.value = true
        error.value = ''
        result.value = ''
        try {
          const response = await props.host.invoke('status', {})
          result.value = response && response.listening ? labels.listening : labels.stopped
          if (response && response.data_read_only) error.value = labels.readOnly
        } catch (reason) {
          error.value = reason instanceof Error ? reason.message : String(reason)
        } finally {
          busy.value = false
        }
      }

      return () => h('section', { class: 'cuberite-page' }, [
        h('h2', labels.title),
        h('p', labels.description),
        error.value ? h(NAlert, { type: 'error', showIcon: false }, { default: () => error.value }) : null,
        h('label', { class: 'cuberite-row cuberite-switch' }, [
          h('span', labels.enabled),
          h(NSwitch, { value: serviceEnabled.value, 'onUpdate:value': (value) => { serviceEnabled.value = value } }),
        ]),
        h('label', { class: 'cuberite-row' }, [
          h('span', labels.port),
          h(NInputNumber, { value: listenPort.value, min: 1024, max: 65535, precision: 0, 'onUpdate:value': (value) => { listenPort.value = value ?? 25565 } }),
        ]),
        h('label', { class: 'cuberite-row' }, [
          h('span', labels.players),
          h(NInputNumber, { value: maxPlayers.value, min: 1, max: 4, precision: 0, 'onUpdate:value': (value) => { maxPlayers.value = value ?? 2 } }),
        ]),
        h('label', { class: 'cuberite-row' }, [
          h('span', labels.view),
          h(NInputNumber, { value: viewDistance.value, min: 2, max: 8, precision: 0, 'onUpdate:value': (value) => { viewDistance.value = value ?? 4 } }),
        ]),
        h('label', { class: 'cuberite-row' }, [
          h('span', labels.auth),
          h(NSwitch, { value: authenticate.value, 'onUpdate:value': (value) => { authenticate.value = value } }),
        ]),
        h('div', { class: 'cuberite-actions' }, [
          h(NButton, { type: 'primary', secondary: true, loading: busy.value, onClick: status }, {
            default: () => busy.value ? labels.checking : labels.status,
          }),
          result.value ? h('code', result.value) : null,
        ]),
        h('p', { class: 'cuberite-hint' }, labels.hint),
        h('div', { class: 'cuberite-log' }, [
          h('div', { class: 'cuberite-log-head' }, [
            h('strong', labels.logTitle),
            h('small', logLive.value ? labels.logLive : labels.logOffline),
          ]),
          h('pre', { class: 'cuberite-log-body', ref: logBox, role: 'log' },
            logLines.value.length ? logLines.value.join('\n') : labels.logEmpty),
        ]),
      ])
    },
  })

  runtime.register('minecraft-cuberite', {
    apiVersion: 1,
    component: Page,
    styles: [`
      .cuberite-page { display: grid; gap: 14px; }
      .cuberite-page h2, .cuberite-page p { margin: 0; }
      .cuberite-row { display: grid; gap: 7px; }
      .cuberite-row .n-switch { justify-self: start; }
      .cuberite-row > span { font-size: 13px; font-weight: 600; }
      .cuberite-switch { grid-template-columns: 1fr auto; align-items: center; }
      .cuberite-actions { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; }
      .cuberite-hint { font-size: 13px; opacity: 0.8; }
      .cuberite-log { display: grid; gap: 8px; }
      .cuberite-log-head { display: flex; justify-content: space-between; align-items: baseline; gap: 12px; }
      .cuberite-log-head small { opacity: 0.7; font-size: 12px; }
      .cuberite-log-body { margin: 0; max-height: 360px; overflow: auto; padding: 10px 12px; border-radius: 8px; background: #111; color: #d7ffce; font: 12px/1.45 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; white-space: pre-wrap; overflow-wrap: anywhere; }
    `],
  })
})()
