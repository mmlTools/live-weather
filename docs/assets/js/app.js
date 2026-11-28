(() => {
  const ROUTES = {
    overview:'overview.html','download-install':'download-install.html',quickstart:'quickstart.html','dock-ui':'dock-ui.html',location:'location.html',
    'theme-builder':'theme-builder.html',themes:'themes.html','theme-settings':'theme-settings.html','browser-source-targeting':'browser-source-targeting.html',
    'weather-data':'weather-data.html','config-files':'config-files.html',performance:'performance.html',troubleshooting:'troubleshooting.html',faq:'faq.html',
    changelog:'changelog.html',credits:'credits.html'
  };
  const sidebar=document.getElementById('sidebar'),backdrop=document.getElementById('sidebarBackdrop'),toggle=document.getElementById('sidebarToggle');
  const search=document.getElementById('navSearch'),content=document.getElementById('docContent'),title=document.querySelector('[data-page-title]');
  const subtitle=document.querySelector('[data-page-subtitle]'),pills=document.getElementById('docPills'),pageToc=document.getElementById('pageToc');
  const slug=()=>{const candidate=location.hash.slice(1).split('/')[0].trim();return ROUTES[candidate]?candidate:'overview'};

  function closeSidebar(){sidebar.classList.remove('is-open');toggle.setAttribute('aria-expanded','false');backdrop.hidden=true}
  function extractMeta(source){const match=source.match(/<!--\s*meta\s*:?\s*({[\s\S]*?})\s*-->/i);if(!match)return{title:'Live Weather',subtitle:'',pills:[]};try{return JSON.parse(match[1])}catch{return{title:'Live Weather',subtitle:'',pills:[]}}}
  function renderPills(items=[]){pills.replaceChildren(...items.map(item=>{const node=document.createElement('span');node.className='pill';node.textContent=item;return node}))}
  function makeId(text,index){return text.toLowerCase().replace(/[^a-z0-9]+/g,'-').replace(/^-|-$/g,'')||`section-${index}`}
  function buildToc(){const headings=[...content.querySelectorAll(':scope>h2,:scope>h3')];pageToc?.replaceChildren(...headings.map((heading,index)=>{heading.id=heading.id||makeId(heading.textContent,index);const link=document.createElement('a');link.href=`#${slug()}/${heading.id}`;link.dataset.level=heading.tagName.slice(1);link.textContent=heading.textContent;link.addEventListener('click',event=>{event.preventDefault();heading.scrollIntoView({behavior:'smooth',block:'start'})});return link}))}
  function addCopyButtons(){content.querySelectorAll('pre').forEach(pre=>{const button=document.createElement('button');button.type='button';button.className='copy-btn';button.textContent='Copy';button.addEventListener('click',async()=>{try{await navigator.clipboard.writeText((pre.querySelector('code')||pre).innerText.trimEnd());button.textContent='Copied'}catch{button.textContent='Unable to copy'}setTimeout(()=>{button.textContent='Copy'},1200)});pre.appendChild(button)})}

  async function loadPage(route){
    const current=ROUTES[route]?route:'overview';
    document.querySelectorAll('.nav__link').forEach(link=>{const active=link.dataset.nav===current;link.classList.toggle('is-active',active);active?link.setAttribute('aria-current','page'):link.removeAttribute('aria-current')});
    title.textContent='Loading…';subtitle.textContent='';content.innerHTML='<p>Loading documentation…</p>';pageToc?.replaceChildren();
    try{
      const response=await fetch(`pages/${ROUTES[current]}`,{cache:'no-store'});if(!response.ok)throw new Error(`HTTP ${response.status}`);
      const source=await response.text(),meta=extractMeta(source);title.textContent=meta.title||'Live Weather';subtitle.textContent=meta.subtitle||'';
      document.title=`${meta.title||'Live Weather'} · Live Weather docs`;renderPills(meta.pills);content.innerHTML=source.replace(/<!--\s*meta\s*:?\s*{[\s\S]*?}\s*-->\s*/i,'');
      addCopyButtons();buildToc();document.dispatchEvent(new CustomEvent('liveweather:page',{detail:{slug:current,root:content}}));window.scrollTo({top:0,behavior:'auto'});closeSidebar();
    }catch(error){title.textContent='Page unavailable';subtitle.textContent='The documentation fragment could not be loaded.';renderPills([]);content.innerHTML=`<div class="warn"><strong>Unable to load this page.</strong> ${String(error.message||error)}</div>`}
  }
  toggle.addEventListener('click',()=>{const open=sidebar.classList.toggle('is-open');toggle.setAttribute('aria-expanded',String(open));backdrop.hidden=!open});backdrop.addEventListener('click',closeSidebar);
  search.addEventListener('input',()=>{const query=search.value.trim().toLowerCase();document.querySelectorAll('.nav__link').forEach(link=>{link.hidden=Boolean(query)&&!link.textContent.toLowerCase().includes(query)});document.querySelectorAll('.nav__section').forEach(section=>{let node=section.nextElementSibling,visible=false;while(node&&!node.classList.contains('nav__section')){if(node.classList.contains('nav__link')&&!node.hidden)visible=true;node=node.nextElementSibling}section.hidden=Boolean(query)&&!visible})});
  document.addEventListener('keydown',event=>{if(event.key==='/'&&!/INPUT|TEXTAREA|SELECT/.test(document.activeElement.tagName)){event.preventDefault();search.focus()}if(event.key==='Escape'){search.value='';search.dispatchEvent(new Event('input'));search.blur();closeSidebar()}});
  window.addEventListener('hashchange',()=>loadPage(slug()));if(!location.hash)history.replaceState(null,'','#overview');loadPage(slug());
})();
