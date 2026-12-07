<script setup lang="ts">
import { computed, onMounted, onUnmounted, ref } from 'vue'
import { RouterView, useRoute, useRouter } from 'vue-router'
import { NButton, NIcon } from 'naive-ui'
import {
  AppsOutline,
  BatteryFullOutline,
  CloseOutline,
  ContractOutline,
  DocumentTextOutline,
  FolderOpenOutline,
  HomeOutline,
  LogoWindows,
  MoonOutline,
  RemoveOutline,
  SquareOutline,
  SunnyOutline,
  VolumeHighOutline,
  WifiOutline,
} from '@vicons/ionicons5'
import Vue3DraggableResizable from 'vue3-draggable-resizable'
import 'vue3-draggable-resizable/dist/Vue3DraggableResizable.css'
import { useThemeStore } from '@/stores/theme'

interface WindowRect {
  x: number
  y: number
  width: number
  height: number
}

const theme = useThemeStore()
const route = useRoute()
const router = useRouter()

const desktopWorkspace = ref<HTMLElement | null>(null)
const workspaceSize = ref({ width: 0, height: 0 })
const windowX = ref(0)
const windowY = ref(0)
const windowWidth = ref(0)
const windowHeight = ref(0)
const windowOpen = ref(true)
const windowMinimized = ref(false)
const windowMaximized = ref(false)
const windowActive = ref(true)
const draggableWindowKey = ref(0)
const now = ref(new Date())
const restoreRect = ref<WindowRect | null>(null)

const resizeHandles = computed(() =>
  windowMaximized.value ? [] : ['tl', 'tm', 'tr', 'ml', 'mr', 'bl', 'bm', 'br'],
)
const minimumWidth = computed(() => Math.min(460, workspaceSize.value.width))
const minimumHeight = computed(() => Math.min(300, workspaceSize.value.height))
const windowTitle = computed(() => {
  const pageTitle = route.meta.title
  return typeof pageTitle === 'string' ? pageTitle : '工作台'
})
const clockTime = computed(() =>
  now.value.toLocaleTimeString('zh-CN', { hour: '2-digit', minute: '2-digit' }),
)
const clockDate = computed(() =>
  now.value.toLocaleDateString('zh-CN', { month: '2-digit', day: '2-digit', weekday: 'short' }),
)

let workspaceObserver: ResizeObserver | undefined
let clockTimer: number | undefined
let hasInitialRect = false

function updateWorkspaceSize() {
  const workspace = desktopWorkspace.value
  if (!workspace) return

  const { width, height } = workspace.getBoundingClientRect()
  const nextWidth = Math.round(width)
  const nextHeight = Math.round(height)
  if (nextWidth === workspaceSize.value.width && nextHeight === workspaceSize.value.height) return

  workspaceSize.value = { width: nextWidth, height: nextHeight }
  if (!nextWidth || !nextHeight) return

  if (!hasInitialRect) {
    windowWidth.value = Math.min(960, Math.max(0, nextWidth - 48))
    windowHeight.value = Math.min(680, Math.max(0, nextHeight - 48))
    windowX.value = Math.round((nextWidth - windowWidth.value) / 2)
    windowY.value = Math.round((nextHeight - windowHeight.value) / 2)
    hasInitialRect = true
  } else if (windowMaximized.value) {
    windowX.value = 0
    windowY.value = 0
    windowWidth.value = nextWidth
    windowHeight.value = nextHeight
  } else {
    windowWidth.value = Math.min(windowWidth.value, nextWidth)
    windowHeight.value = Math.min(windowHeight.value, nextHeight)
    windowX.value = Math.min(windowX.value, nextWidth - windowWidth.value)
    windowY.value = Math.min(windowY.value, nextHeight - windowHeight.value)
  }

  draggableWindowKey.value += 1
}

function openWindow(path: string) {
  windowOpen.value = true
  windowMinimized.value = false
  windowActive.value = true
  void router.push(path)
}

function toggleMinimize() {
  windowMinimized.value = !windowMinimized.value
}

function toggleMaximize() {
  if (!windowMaximized.value) {
    restoreRect.value = {
      x: windowX.value,
      y: windowY.value,
      width: windowWidth.value,
      height: windowHeight.value,
    }
    windowX.value = 0
    windowY.value = 0
    windowWidth.value = workspaceSize.value.width
    windowHeight.value = workspaceSize.value.height
    windowMaximized.value = true
  } else {
    windowMaximized.value = false
    if (restoreRect.value) {
      windowWidth.value = Math.min(restoreRect.value.width, workspaceSize.value.width)
      windowHeight.value = Math.min(restoreRect.value.height, workspaceSize.value.height)
      windowX.value = Math.min(restoreRect.value.x, workspaceSize.value.width - windowWidth.value)
      windowY.value = Math.min(restoreRect.value.y, workspaceSize.value.height - windowHeight.value)
    }
  }
}

function closeWindow() {
  if (windowMaximized.value) toggleMaximize()
  windowOpen.value = false
  windowMinimized.value = false
}

function toggleTaskbarWindow() {
  if (windowOpen.value && !windowMinimized.value) {
    windowMinimized.value = true
  } else {
    openWindow(route.path)
  }
}

onMounted(() => {
  if (desktopWorkspace.value) {
    workspaceObserver = new ResizeObserver(updateWorkspaceSize)
    workspaceObserver.observe(desktopWorkspace.value)
    updateWorkspaceSize()
  }
  clockTimer = window.setInterval(() => {
    now.value = new Date()
  }, 30_000)
})

onUnmounted(() => {
  workspaceObserver?.disconnect()
  if (clockTimer !== undefined) window.clearInterval(clockTimer)
})
</script>

<template>
  <main class="desktop-shell" :class="{ 'desktop-theme-dark': theme.isDark }">
    <section ref="desktopWorkspace" class="desktop-workspace" aria-label="桌面工作区">
      <div class="desktop-shortcuts">
        <button class="desktop-shortcut" type="button" @click="openWindow('/')">
          <span class="desktop-shortcut-icon"
            ><NIcon size="28"><HomeOutline /></NIcon
          ></span>
          <span>工作台</span>
        </button>
        <button class="desktop-shortcut" type="button" @click="openWindow('/guide')">
          <span class="desktop-shortcut-icon"
            ><NIcon size="28"><DocumentTextOutline /></NIcon
          ></span>
          <span>模板页面</span>
        </button>
        <button class="desktop-shortcut" type="button" @click="openWindow('/')">
          <span class="desktop-shortcut-icon"
            ><NIcon size="28"><FolderOpenOutline /></NIcon
          ></span>
          <span>文件资源管理器</span>
        </button>
      </div>

      <div class="desktop-caption" aria-hidden="true">
        <span class="desktop-caption-mark"
          ><NIcon size="18"><AppsOutline /></NIcon
        ></span>
        <span>UI TEMPLATE DESKTOP</span>
      </div>

      <Vue3DraggableResizable
        v-if="windowOpen && !windowMinimized && workspaceSize.width > 0"
        :key="draggableWindowKey"
        v-model:x="windowX"
        v-model:y="windowY"
        v-model:w="windowWidth"
        v-model:h="windowHeight"
        v-model:active="windowActive"
        :init-w="windowWidth"
        :init-h="windowHeight"
        :min-w="minimumWidth"
        :min-h="minimumHeight"
        :parent="true"
        :draggable="!windowMaximized"
        :resizable="!windowMaximized"
        :handles="resizeHandles"
        class-name-active="window-resizable-active"
        class-name-dragging="window-dragging"
        class-name-handle="window-resize-handle"
      >
        <section class="desktop-window">
          <header class="window-titlebar" @dblclick="toggleMaximize">
            <div class="window-title">
              <span class="window-title-icon"
                ><NIcon size="17"><LogoWindows /></NIcon
              ></span>
              <span class="window-title-text">UI 模板 · {{ windowTitle }}</span>
            </div>
            <div class="window-controls" @mousedown.stop @dblclick.stop>
              <NButton
                quaternary
                circle
                size="small"
                title="最小化"
                aria-label="最小化窗口"
                @click.stop="toggleMinimize"
              >
                <template #icon
                  ><NIcon><RemoveOutline /></NIcon
                ></template>
              </NButton>
              <NButton
                quaternary
                circle
                size="small"
                :title="windowMaximized ? '还原' : '最大化'"
                :aria-label="windowMaximized ? '还原窗口' : '最大化窗口'"
                @click.stop="toggleMaximize"
              >
                <template #icon>
                  <NIcon>
                    <component :is="windowMaximized ? ContractOutline : SquareOutline" />
                  </NIcon>
                </template>
              </NButton>
              <NButton
                quaternary
                circle
                size="small"
                class="window-close-button"
                title="关闭"
                aria-label="关闭窗口"
                @click.stop="closeWindow"
              >
                <template #icon
                  ><NIcon><CloseOutline /></NIcon
                ></template>
              </NButton>
            </div>
          </header>

          <div class="window-body" @mousedown.stop>
            <RouterView />
          </div>
        </section>
      </Vue3DraggableResizable>
    </section>

    <footer class="desktop-taskbar" aria-label="任务栏">
      <button
        class="taskbar-start"
        type="button"
        aria-label="打开工作台"
        title="打开工作台"
        @click="openWindow('/')"
      >
        <NIcon size="22"><LogoWindows /></NIcon>
      </button>

      <button
        v-if="windowOpen"
        class="taskbar-app"
        :class="{ 'taskbar-app-active': !windowMinimized }"
        type="button"
        @click="toggleTaskbarWindow"
      >
        <NIcon size="18"><HomeOutline /></NIcon>
        <span>UI 模板</span>
      </button>

      <div class="taskbar-spacer" />

      <div class="system-tray">
        <button
          class="tray-theme-button"
          type="button"
          :aria-label="theme.isDark ? '切换浅色主题' : '切换深色主题'"
          title="切换主题"
          @click="theme.toggle()"
        >
          <NIcon size="17">
            <component :is="theme.isDark ? SunnyOutline : MoonOutline" />
          </NIcon>
        </button>
        <NIcon size="16"><WifiOutline /></NIcon>
        <NIcon size="16"><VolumeHighOutline /></NIcon>
        <NIcon size="18"><BatteryFullOutline /></NIcon>
        <div class="tray-clock">
          <span>{{ clockTime }}</span>
          <span>{{ clockDate }}</span>
        </div>
      </div>
    </footer>
  </main>
</template>
