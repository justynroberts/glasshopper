// MIT License - Copyright (c) fintonlabs.com
// Runs before first paint so the saved theme doesn't flash.
(() => {
  const names = ["glass", "flat", "studio"];
  const asked = new URLSearchParams(location.search).get("theme");
  let saved = null;
  try { saved = localStorage.getItem("glasshopper-theme"); } catch { /* storage blocked */ }
  document.documentElement.dataset.theme = names.find((n) => n === asked) || names.find((n) => n === saved) || "glass";
})();
