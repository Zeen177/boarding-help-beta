const API = "/api";
async function api(path, method = "GET", body) {
  const r = await fetch(API + path, { method, headers: { "Content-Type": "application/json" }, body: body ? JSON.stringify(body) : undefined });
  const j = await r.json().catch(() => ({ error: "bad response" }));
  if (!r.ok) throw new Error(j.error || ("HTTP " + r.status));
  return j;
}
const $ = (s) => document.querySelector(s);
function opts(sel, items, val, txt) { sel.innerHTML = items.map(i => `<option value="${i[val]}">${esc(i[txt])}</option>`).join(""); }
function esc(s) { return String(s).replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c])); }
const NAV = `<nav><a href="/">Home</a><a href="/rider.html">Rider</a><a href="/driver.html">Driver</a><a href="/ops.html">Operator</a></nav>`;
const BANNER = `<div class="banner" role="note">Beta prototype. All data (buses, stops, ETA) is SIMULATED. Do not use for real trips.</div>`;
