// MIT License - Copyright (c) fintonlabs.com
(() => {
  const dialog = document.getElementById("about");
  document.getElementById("about-key").addEventListener("click", () => dialog.showModal());
  dialog.addEventListener("click", (e) => { if (e.target === dialog || e.target.closest("[data-close]")) dialog.close(); });
})();
