(() => {
  const runtime = window.OneKVMPluginUI.v1
  const { computed, defineComponent, h, onBeforeUnmount, ref } = runtime.vue
  const { NAlert, NButton, NInputNumber, NSwitch } = runtime.naive
  const labels = runtime.i18n.createMessages({
    default: {
      title: 'Minecraft',
      description: 'Lightweight Minecraft 1.8–1.12.2 server. Connect to this device on the listen port. Keep view distance low on NanoKVM.',
      enabled: 'Minecraft server',
      port: 'Listen port',
      players: 'Max players',
      view: 'View distance',
      auth: 'Online mode',
      status: 'Check status',
      checking: 'Checking…',
      listening: 'Listening',
      stopped: 'Not listening',
      hint: 'Use a 1.12.2 (or 1.8–1.12.2) client. The world is stored in this extension’s data directory.',
    },
    zh: {
      title: 'Minecraft',
      description: '轻量 Minecraft 1.8–1.12.2 服务器。用监听端口连接本机。NanoKVM 上请把视距压低。',
      enabled: 'Minecraft 服务器',
      port: '监听端口',
      players: '最大玩家数',
      view: '视距',
      auth: '正版验证',
      status: '检查状态',
      checking: '正在检查…',
      listening: '正在监听',
      stopped: '未监听',
      hint: '请使用 1.12.2（或 1.8–1.12.2）客户端。世界保存在本扩展的数据目录。',
    },
    'zh-TW': {
      title: 'Minecraft',
      description: '輕量 Minecraft 1.8–1.12.2 伺服器。用監聽連接埠連到本機。NanoKVM 上請把視距壓低。',
      enabled: 'Minecraft 伺服器',
      port: '監聽連接埠',
      players: '最大玩家數',
      view: '視距',
      auth: '正版驗證',
      status: '檢查狀態',
      checking: '正在檢查…',
      listening: '正在監聽',
      stopped: '未監聽',
      hint: '請使用 1.12.2（或 1.8–1.12.2）用戶端。世界保存在本擴充的資料目錄。',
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
      onBeforeUnmount(unregister)

      async function status() {
        busy.value = true
        error.value = ''
        result.value = ''
        try {
          const response = await props.host.invoke('status', {})
          result.value = response && response.listening ? labels.listening : labels.stopped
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
        h('label', { class: 'cuberite-row cuberite-switch' }, [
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
      .cuberite-row > span { font-size: 13px; font-weight: 600; }
      .cuberite-switch { grid-template-columns: 1fr auto; align-items: center; }
      .cuberite-actions { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; }
      .cuberite-hint { font-size: 13px; opacity: 0.8; }
    `],
  })
})()
