// NovaStar64 site: the download for your system from the newest release, the rewind scrubber, the tabs, the cartridge
// that shrinks into the corner, and the entrances. Without this script every link still goes to the releases page and
// every panel is shown.
(() => {
  "use strict";
  document.documentElement.classList.add("js");

  const REPO = "V-B0/NovaStar64";
  const RELEASES = `https://github.com/${REPO}/releases/latest`;
  const reduceMotion = matchMedia("(prefers-reduced-motion: reduce)").matches;
  const $ = (sel, root = document) => root.querySelector(sel);
  const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];

  // --- Which system is this? ----------------------------------------------------------------------------------
  const ua = navigator.userAgent;
  const platform = (navigator.userAgentData && navigator.userAgentData.platform) || navigator.platform || "";
  const mobile = /Android|iPhone|iPad|iPod/i.test(ua);
  let os = "mac";
  if (/Win/i.test(platform) || /Windows/i.test(ua)) os = "windows";
  else if (/Linux|X11|CrOS/i.test(platform + ua) && !/Android/i.test(ua)) os = "linux";
  const OS_NAME = { mac: "macOS", windows: "Windows", linux: "Linux" };

  // --- The newest release: file names, sizes and links ----------------------------------------------------------
  const files = {}; // mac, windows, portable, linux, sums -> { url, name, size }
  const PATTERNS = {
    mac: /macOS\.dmg$/i,
    windows: /Setup\.exe$/i,
    portable: /portable\.zip$/i,
    linux: /\.AppImage$/i,
    sums: /^SHA256SUMS\.txt$/i,
  };
  const megabytes = (bytes) => `${Math.round(bytes / 1048576)} MB`;

  function applyDownloads() {
    const main = files[os];
    for (const a of $$("[data-download]")) a.href = mobile ? RELEASES : (main ? main.url : RELEASES);
    const label = $("[data-download-label]");
    if (label) label.textContent = mobile ? "Get it for your computer" : `Download for ${OS_NAME[os]}`;
    const shortLabel = $("[data-download-short]");
    if (shortLabel && !mobile) shortLabel.textContent = `Download for ${OS_NAME[os]}`;
    for (const key of ["mac", "windows", "linux"]) {
      const f = files[key];
      const name = $(`[data-file="${key}"]`);
      const size = $(`[data-size="${key}"]`);
      if (f && name) name.textContent = f.name;
      if (f && size) size.textContent = megabytes(f.size);
    }
    const portable = $('[data-file-link="portable"]');
    if (portable && files.portable) portable.href = files.portable.url;
    const sums = $("[data-sums]");
    if (sums && files.sums) sums.href = files.sums.url;
    showOs(currentOs);
  }

  fetch(`https://api.github.com/repos/${REPO}/releases/latest`, { headers: { Accept: "application/vnd.github+json" } })
    .then((r) => (r.ok ? r.json() : Promise.reject(r.status)))
    .then((release) => {
      for (const asset of release.assets || []) {
        for (const [key, re] of Object.entries(PATTERNS)) {
          if (re.test(asset.name)) files[key] = { url: asset.browser_download_url, name: asset.name, size: asset.size };
        }
      }
      const version = String(release.tag_name || "").replace(/^v/, "");
      if (version) for (const el of $$("[data-version]")) el.textContent = version;
      applyDownloads();
    })
    .catch(() => applyDownloads()); // no release yet, offline, or rate-limited: the links go to the releases page

  // --- From download to playing: one system at a time ----------------------------------------------------------
  let currentOs = os;
  function showOs(which) {
    currentOs = which;
    for (const b of $$("[data-os]")) b.setAttribute("aria-selected", String(b.dataset.os === which));
    for (const s of $$("[data-slip]")) s.classList.toggle("is-active", s.dataset.slip === which);
    const button = $("[data-os-download]");
    if (button) {
      const f = files[which];
      button.href = f ? f.url : RELEASES;
      button.textContent = `Download for ${OS_NAME[which]}${f ? ` · ${megabytes(f.size)}` : ""}`;
    }
  }
  for (const b of $$("[data-os]")) b.addEventListener("click", () => showOs(b.dataset.os));
  showOs(os);

  // --- Rewind, save states, library ----------------------------------------------------------------------------
  function showTab(name) {
    for (const b of $$("[data-tab]")) b.setAttribute("aria-selected", String(b.dataset.tab === name));
    for (const p of $$("[data-panel]")) p.classList.toggle("is-active", p.dataset.panel === name);
    for (const c of $$("[data-copy]")) c.classList.toggle("is-active", c.dataset.copy === name);
  }
  for (const b of $$("[data-tab]")) b.addEventListener("click", () => showTab(b.dataset.tab));
  showTab("rewind");

  // The scrubber: 26 real frames, the newest last, like the strip along the bottom of the emulator's window.
  const FRAMES = 26;
  const frameUrl = (i) => `media/rewind/${String(i).padStart(2, "0")}.jpg`;
  const frame = $("[data-frame]");
  const scrub = $("[data-scrub]");
  const strip = $("[data-strip]");
  const thumbs = [];
  if (strip) {
    for (let i = 0; i < FRAMES; i += 2) {
      const img = new Image(160, 112);
      img.src = frameUrl(i + 1 < FRAMES ? i + 1 : i);
      img.alt = "";
      img.loading = "lazy";
      img.dataset.index = String(i + 1);
      strip.append(img);
      thumbs.push(img);
    }
  }
  const cache = [];
  function preload() {
    for (let i = 0; i < FRAMES; i++) if (!cache[i]) { cache[i] = new Image(); cache[i].src = frameUrl(i); }
  }
  function setFrame(i) {
    if (!frame) return;
    frame.src = frameUrl(i);
    frame.alt = i === FRAMES - 1
      ? "Super Mario 64 in NovaStar64: Lakitu over the castle moat, the newest picture on the rewind strip"
      : `Super Mario 64 in NovaStar64: the rewind strip, ${(FRAMES - 1 - i) * 16} frames back`;
    for (const t of thumbs) t.classList.toggle("is-near", Math.abs(Number(t.dataset.index) - i) <= 1);
  }
  if (scrub) {
    scrub.addEventListener("pointerdown", preload, { once: true });
    scrub.addEventListener("focus", preload, { once: true });
    scrub.addEventListener("input", () => setFrame(Number(scrub.value)));
    setFrame(Number(scrub.value));
  }

  // --- The cartridge shrinks into the corner, and the stub takes over --------------------------------------------
  const hero = $(".hero");
  const cart = $(".cart");
  const stub = $(".stub");
  let ticking = false;
  function onScroll() {
    ticking = false;
    if (!hero || !cart) return;
    const travel = hero.offsetHeight - innerHeight;
    const p = Math.min(1, Math.max(0, scrollY / Math.max(1, travel)));
    if (!reduceMotion) cart.style.setProperty("--p", p.toFixed(3));
    if (stub) stub.classList.toggle("is-shown", scrollY > travel * 0.85 && !footerInView);
  }
  // The stub steps aside over the footer: the footer is orange and carries its own links.
  let footerInView = false;
  const footer = $(".back");
  if (footer) new IntersectionObserver(([e]) => { footerInView = e.isIntersecting; onScroll(); }).observe(footer);
  addEventListener("scroll", () => { if (!ticking) { ticking = true; requestAnimationFrame(onScroll); } }, { passive: true });
  onScroll();

  // --- The clip plays only while it is on screen, and not at all for reduced motion -------------------------------
  const clip = $(".cart__clip");
  if (clip) {
    if (reduceMotion) { clip.removeAttribute("autoplay"); clip.pause(); }
    else new IntersectionObserver(([e]) => (e.isIntersecting ? clip.play().catch(() => {}) : clip.pause())).observe(clip);
  }

  // --- Entrances: each section's parts rise in, one after another, once -----------------------------------------
  const groups = [
    [".plate", ".tabs, .plate__copy.is-active h2, .plate__copy.is-active p, .plate__actions, .plate__picture"],
    [".spec", ".spec__picture, .sheet h2, .sheet__group"],
    [".tiles", ".tiles h2, .tile"],
    [".slip-section", ".slip-section__intro > *, .slips"],
    [".faq", ".faq__word, details"],
    [".back", ".back__top, .back__line, .back__meta"],
  ];
  const seen = new IntersectionObserver((entries) => {
    for (const e of entries) if (e.isIntersecting) { e.target.classList.add("is-in"); seen.unobserve(e.target); }
  }, { rootMargin: "0px 0px -10% 0px" });
  for (const [section, parts] of groups) {
    const root = $(section);
    if (!root) continue;
    $$(parts, root).forEach((el, i) => {
      el.dataset.in = "";
      el.style.setProperty("--i", String(Math.min(i, 8)));
      seen.observe(el);
    });
  }
})();
