/* Live Weather docs SPA loader (hash routing + page fragments in /pages) */
(() => {
  const sidebar = document.getElementById('sidebar');
  const sidebarToggle = document.getElementById('sidebarToggle');
  const navSearch = document.getElementById('navSearch');
  const docContent = document.getElementById('docContent');
  const pageTitleEl = document.querySelector('[data-page-title]');
  const pageSubtitleEl = document.querySelector('[data-page-subtitle]');
  const docPills = document.getElementById('docPills');

  const ROUTES = {
    "overview": "overview.html",
    "download-install": "download-install.html",
    "setup": "setup.html",
    "widget-builder": "widget-builder.html",
    "obs-browser-source": "obs-browser-source.html",
    "recommended-settings": "recommended-settings.html",
    "multi-scenes": "multi-scenes.html",
    "query-params": "query-params.html",
    "performance": "performance.html",
    "troubleshooting": "troubleshooting.html",
    "faq": "faq.html",
    "changelog": "changelog.html",
    "ai-prompt": "ai-prompt.html",
    "privacy": "privacy.html",
    "credits": "credits.html"
  };

  function getSlug() {
    const raw = (location.hash || '').replace(/^#/, '').trim();
    return raw && ROUTES[raw] ? raw : 'overview';
  }

  function setActiveNav(slug) {
    document.querySelectorAll('.nav__link').forEach(a => {
      const is = a.getAttribute('data-nav') === slug;
      a.classList.toggle('is-active', is);
      if (is) a.setAttribute('aria-current', 'page');
      else a.removeAttribute('aria-current');
    });
  }

  function renderPills(pills) {
    docPills.innerHTML = '';
    if (!Array.isArray(pills) || !pills.length) return;
    const frag = document.createDocumentFragment();
    pills.forEach(t => {
      const s = document.createElement('span');
      s.className = 'pill';
      s.textContent = String(t);
      frag.appendChild(s);
    });
    docPills.appendChild(frag);
  }

  function extractMeta(htmlText) {
    // Accept: <!--meta {...}--> OR <!-- meta: {...} -->
    const m = htmlText.match(/<!--\s*meta\s*:?\s*({[\s\S]*?})\s*-->/i);
    if (!m) return { title: 'Live Weather', subtitle: '', pills: [] };
    try {
      const meta = JSON.parse(m[1]);
      return {
        title: meta.title || 'Live Weather',
        subtitle: meta.subtitle || '',
        pills: Array.isArray(meta.pills) ? meta.pills : []
      };
    } catch (e) {
      return { title: 'Live Weather', subtitle: '', pills: [] };
    }
  }

  function enhanceCodeBlocks(scope) {
    const pres = scope.querySelectorAll('pre');
    pres.forEach(pre => {
      if (pre.querySelector('.copy-btn')) return;
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'copy-btn';
      btn.textContent = 'Copy';
      btn.addEventListener('click', async () => {
        const codeEl = pre.querySelector('code') || pre;
        const text = codeEl.innerText.replace(/\n+$/, '');
        try {
          await navigator.clipboard.writeText(text);
          btn.textContent = 'Copied!';
          setTimeout(() => (btn.textContent = 'Copy'), 900);
        } catch (e) {
          btn.textContent = 'Failed';
          setTimeout(() => (btn.textContent = 'Copy'), 900);
        }
      });
      pre.appendChild(btn);
    });
  }

  async function loadPage(slug) {
    const file = ROUTES[slug] || ROUTES['overview'];
    const url = `pages/${file}`;

    pageTitleEl.textContent = 'Loading…';
    pageSubtitleEl.textContent = '';
    docContent.innerHTML = '';

    setActiveNav(slug);

    try {
      const res = await fetch(url, { cache: 'no-store' });
      if (!res.ok) throw new Error(`Failed to load ${url} (${res.status})`);
      const htmlText = await res.text();

      const meta = extractMeta(htmlText);
      pageTitleEl.textContent = meta.title;
      pageSubtitleEl.textContent = meta.subtitle || '';
      document.title = `${meta.title} • Live Weather Docs`;
      renderPills(meta.pills);

      // Strip meta comment before render (keeps content clean)
      const cleaned = htmlText.replace(/<!--\s*meta\s*:?\s*{[\s\S]*?}\s*-->\s*/i, '');
      docContent.innerHTML = cleaned;

      enhanceCodeBlocks(docContent);

      // focus main content for accessibility on route change
      const main = document.getElementById('content');
      if (main) main.focus({ preventScroll: true });
      window.scrollTo({ top: 0, behavior: 'instant' });
    } catch (err) {
      pageTitleEl.textContent = 'Error';
      pageSubtitleEl.textContent = 'Could not load documentation page.';
      docContent.innerHTML = `
        <h1>Couldn’t load this page</h1>
        <p class="lead">The page <code>${slug}</code> failed to load.</p>
        <div class="warn">
          <strong>Error:</strong> ${String(err && err.message ? err.message : err)}
        </div>
        <p>Try refreshing, or pick a different topic from the sidebar.</p>
      `;
    }
  }

  function initSidebarToggle() {
    if (!sidebarToggle) return;
    sidebarToggle.addEventListener('click', () => {
      const open = sidebar.classList.toggle('is-open');
      sidebarToggle.setAttribute('aria-expanded', open ? 'true' : 'false');
    });
  }

  function initNavSearch() {
    if (!navSearch) return;
    navSearch.addEventListener('input', () => {
      const q = navSearch.value.trim().toLowerCase();
      const links = document.querySelectorAll('.nav__link');
      const sections = document.querySelectorAll('.nav__section');

      // reset
      if (!q) {
        links.forEach(a => a.style.display = '');
        sections.forEach(s => s.style.display = '');
        return;
      }

      // filter links
      const showSection = new Map();
      links.forEach(a => {
        const txt = (a.textContent || '').toLowerCase();
        const ok = txt.includes(q);
        a.style.display = ok ? '' : 'none';

        // mark the nearest previous section as visible if any link under it is visible
        const prev = a.previousElementSibling;
        // We'll compute sections by scanning DOM below
      });

      // Show only sections that have at least one visible link following them until next section
      const nav = document.querySelector('.nav');
      if (!nav) return;
      const children = Array.from(nav.children);
      let currentSection = null;
      let sectionHasVisibleLink = false;

      const flush = () => {
        if (currentSection) {
          currentSection.style.display = sectionHasVisibleLink ? '' : 'none';
        }
      };

      children.forEach(el => {
        if (el.classList.contains('nav__section')) {
          flush();
          currentSection = el;
          sectionHasVisibleLink = false;
        } else if (el.classList.contains('nav__link')) {
          if (el.style.display !== 'none') sectionHasVisibleLink = true;
        }
      });
      flush();
    });
  }

  function boot() {
    initSidebarToggle();
    initNavSearch();

    // Ensure hash exists
    if (!location.hash) location.hash = '#overview';
    loadPage(getSlug());

    window.addEventListener('hashchange', () => loadPage(getSlug()));
  }

  document.addEventListener('DOMContentLoaded', boot);
})();
