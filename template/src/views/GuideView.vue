<script setup lang="ts">
import { NCard, NEmpty, NPageHeader } from 'naive-ui'
</script>

<template>
  <div class="page-container">
    <NPageHeader title="模板页面" subtitle="路由与布局已就绪，可以从这里开始构建页面" />
    <NCard class="page-placeholder">
      <NEmpty description="页面内容区域" />
    </NCard>
  </div>
</template>
