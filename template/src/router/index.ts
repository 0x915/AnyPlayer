import { createRouter, createWebHistory } from 'vue-router'
import HomeView from '../views/HomeView.vue'

const router = createRouter({
  history: createWebHistory(import.meta.env.BASE_URL),
  routes: [
    {
      path: '/',
      name: 'home',
      component: HomeView,
      meta: { title: '工作台' },
    },
    {
      path: '/guide',
      name: 'guide',
      // 路由级代码分割：首次访问时才加载
      component: () => import('../views/GuideView.vue'),
      meta: { title: '模板页面' },
    },
  ],
})

export default router
