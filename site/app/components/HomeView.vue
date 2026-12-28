<script setup lang="ts">
import { roadmap } from "../../lib/roadmap";

const { lang } = defineProps<{ lang: Lang }>();
const { url } = useLinks();
const h = site.home[lang];
const ui = UI[lang];
const ru = lang === "ru";
const map = url(lang, "roadmap/");
const active = site.issues.filter(i => i.working);
const help = site.issues.filter(i => i.help || i.beginner);
const points = landmarks.map(([id, x, y]) => {
  const stage = roadmap.index.get(id)!;
  const issues = site.issues.filter(i => i.stage === id || (i.stage && roadmap.get(i.stage).ancestors.includes(id)));
  return { id, x, y, copy: stage[lang], issues, active: issues.some(i => i.working) };
});
const demos = h.features.map((feature: { post: string; title: string; text: string }) => {
  const post = site.posts.find(p => p.slug === feature.post && p.versions[lang]);
  if (!post) throw new Error(`Missing ${lang} demonstration: ${feature.post}`);
  return { post, feature };
});
</script>

<template>
  <SitePage :lang="lang" :title="site.settings.title ?? 'Gothic AI'" :here="url(lang)" :other="url(otherLang(lang))" cls="home" current="home">
    <section class="hero">
      <div class="backdrop" aria-hidden="true">
        <SitePicture :src="art('panorama')" :width="1837" :height="856" :widths="[1280, 1837]" sizes="100vw"
          :phone="{ media: '(max-width: 59.99rem)', rest: '(min-width: 60rem)', widths: [800], sizes: '100vw' }" fetchpriority="high" preload />
      </div>
      <div class="pitch">
        <p class="eyebrow">{{ h.eyebrow }} · Jivat Engine</p>
        <h1>{{ h.headline }}<br><span>{{ h.headline_end }}</span></h1>
        <p class="lede">{{ h.lede }}</p>
        <a class="button explore" :href="map">
          <svg width="26" height="26" viewBox="0 0 32 32" fill="none" stroke="currentColor" stroke-width="1.6" aria-hidden="true">
            <circle cx="16" cy="16" r="12"/><path d="M16 0v7m0 18v7M0 16h7m18 0h7M9 23l4-10 10-4-4 10Z"/><path d="M9 23l10-4-6-6Z" fill="currentColor"/>
          </svg>
          {{ ru ? "Открыть карту развития" : "Explore the roadmap" }}
        </a>
      </div>
      <nav class="landmarks" :aria-label="ru ? 'Направления разработки' : 'Development areas'">
        <a v-for="p in points" :key="p.id" :href="map + '#' + p.id" :class="{ burning: p.active }"
          :style="{ '--left': p.x + '%', '--top': p.y + '%' }">
          <span class="pin"><svg viewBox="0 0 32 32" aria-hidden="true"><path :d="icons[p.id]"/></svg></span>
          <b>{{ p.copy.label }}</b>
          <span class="glimpse">
            <strong>{{ p.copy.title }}</strong>
            <span>{{ ru ? "Открытых задач" : "Open issues" }} · {{ p.issues.length }}</span>
            {{ p.issues.find(i => i.working)?.[lang][0] || p.issues[0]?.[lang][0] || p.copy.now }}
          </span>
        </a>
      </nav>
      <span class="art-caption">{{ ru ? "Иллюстрация долины" : "Valley illustration" }}</span>
    </section>
    <section class="in-flight">
      <SectionHead :title="ru ? 'Сейчас в работе' : 'In progress'">
        <a class="arrow" :href="map + '#tasks'">{{ ru ? "Все задачи" : "All issues" }} · {{ site.issues.length }}</a>
      </SectionHead>
      <p v-if="site.preview" class="sample">{{ ru ? "Локальный просмотр привязок" : "Local stage preview" }}</p>
      <div v-for="issue in active.slice(0, 4)" :key="issue.number" class="work-row">
        <a :href="map + '#issue-' + issue.number">
          <span>{{ issue.stage ? roadmap.index.get(issue.stage)![lang].label : (ru ? "Без этапа" : "Unassigned") }}</span>
          <strong>{{ issue[lang][0] }}</strong>
          <span>#{{ issue.number }}</span>
        </a>
        <a v-for="pr in issue.prs" :key="pr" :href="site.settings.repo + '/pull/' + pr">PR #{{ pr }} ↗</a>
      </div>
      <p v-if="!active.length">{{ ru ? "Пока нет задач с отметкой о начале работы или открытым PR." : "No issues marked in progress or linked to an open PR yet." }}</p>
    </section>
    <section class="works">
      <SectionHead :title="h.features_title" :eyebrow="ru ? 'Gothic II · записи из игры' : 'Gothic II · gameplay footage'" />
      <ol class="cards demonstrations">
        <PostCard v-for="demo in demos" :key="demo.post.slug" :post="demo.post" :demo="demo.feature" :lang="lang" :level="3"/>
      </ol>
    </section>
    <DialogueScene :lang="lang" />
    <section class="log">
      <SectionHead :title="h.devlog_title"><a class="arrow" :href="url(lang, 'posts/')">{{ ui.all_posts }}</a></SectionHead>
      <PostCards :lang="lang" :limit="4" :level="3" cls="cards shelf" />
    </section>
    <section class="join">
      <p class="eyebrow">GitHub · {{ ru ? "Открытый код" : "Open source" }}</p>
      <h2>{{ ru ? "Помочь проекту" : "Contribute to Gothic AI" }}</h2>
      <p class="lede">{{ ru ? "Можно проверить диалог, найти ошибку в игре или доработать движок. Для некоторых задач достаточно исходного кода." : "Test a conversation, report a bug or work on the engine. Some tasks only require the source code." }}</p>
      <div class="actions">
        <a class="button" :href="map + (help.length ? '#help' : '#tasks')">{{ ru ? "Выбрать задачу" : "Find a task" }}</a>
        <a class="arrow" :href="site.settings.repo + '/blob/main/CONTRIBUTING.md'">{{ ru ? "Как участвовать" : "Contributor guide" }}</a>
      </div>
    </section>
  </SitePage>
</template>

<style src="../assets/home.css"></style>
