# Echoes QR landing page — build brief

> **Status:** draft · verified 2026-12-11 · owner docs
>
> **Audience:** the web builder (Astrobot). This is the whole specification.
> **Deliverable:** one static page at `https://go-horse.dev/echoes`.

---

## 1. What this page is

Every Echoes device ships with a printed QR code that encodes exactly:

```text
https://go-horse.dev/echoes
```

That QR is the only on-ramp to the control panel. The panel itself is not on
this server: it runs on the ESP32 inside the mask, at `http://echoes.local`, on
the owner's own Wi-Fi. This page is the thin layer between the scan and that
device.

The page has one job: get the owner from "I scanned the sticker" to "the panel
is open", and when that fails, tell them why in the order the failures actually
happen.

---

## 2. The single most important constraint

**The device is asleep most of the time.** Its Wi-Fi radio is torn down a few
minutes after the last real console action, and any button press wakes it again
for the next few minutes. While a track plays from the SD card, the radio is off
by design.

So this page is not a redirect. A scan that lands on a dead `echoes.local` is the
normal case, not the exception. The instruction to press a button must come
**before** the button to open the panel, and it must be impossible to miss.

Corollary: the page cannot detect, probe, or wait for the device. Do not build
anything that pretends to.

---

## 3. Facts the page may state

| Fact | Value |
|---|---|
| Panel address on the LAN | `http://echoes.local` (port 80, plain HTTP) |
| Panel address on the device's own AP | `http://192.168.4.1` |
| Provisioning AP name | `Echoes of Termina` |
| Panel is reachable when | device awake, joined to the same Wi-Fi, no SD track playing |
| Wake gesture | any button press |
| Account, cloud, login, app | none. The panel is device-local |
| This page's own URL | `https://go-horse.dev/echoes` |

`go-horse.dev` is HSTS-preloaded at the TLD level. Every link must be `https`.
The page can never be served or linked over `http`.

## 4. Facts the page must never state

Do not invent any of these, and do not hint at them in copy or imagery:

- an account, sign-in, cloud sync, mobile app, or companion software;
- automatic device discovery, a scanning animation, or a "checking your
  network" state;
- Bluetooth control from the browser (the device does Bluetooth audio, not BLE
  control);
- firmware updates from this page (the panel has its own update card);
- that `echoes.local` works on every network. It does not, which is why the page
  exists.

---

## 5. Page structure

Single column, mobile-first, no navigation, no hero image. One screen of primary
action, then help that a worried person can read.

```text
┌────────────────────────────────────┐
│  ECHOES OF TERMINA        (wordmark)│
│                                    │
│  Your Echoes panel                 │  H1
│  It runs on the mask, on your own  │  lead, 1–2 lines
│  Wi-Fi.                            │
│                                    │
│  ① Press any button on the mask    │  step card, above the CTA
│     The Wi-Fi sleeps after a few   │
│     minutes. A press wakes it.     │
│                                    │
│  ② ┌────────────────────────────┐  │
│    │      Open the panel        │  │  primary CTA, full width
│    └────────────────────────────┘  │
│     Your browser may say          │
│     "Not secure". That's expected.│
│                                    │
│  ───────────────────────────────   │
│                                    │
│  Didn't open?                      │  H2
│  · A card track is playing         │
│  · Different network, or a guest   │
│    network with isolation on       │
│  · A VPN on the phone              │
│  · Android and .local addresses    │
│                                    │
│  ▸ Finding the address             │  <details>
│  ▸ Setting up a new unit           │  <details>
│                                    │
│  go-horse.dev                      │  footer
└────────────────────────────────────┘
```

Requirements:

- The two steps are visually ordered. Step 1 is not a footnote.
- The CTA is one element, full width on mobile, at least 48 px tall, above the
  fold on a 360×640 viewport.
- The help section starts below the fold. It must not compete with the CTA.
- `<details>` for the two collapsible sections, so the page needs no JavaScript
  for its core content.

---

## 6. Copy deck

Use verbatim. If a line does not fit the layout, change the layout, not the
words.

**H1**

> Your Echoes panel

**Lead**

> It runs on the mask, on your own Wi-Fi. Nothing is stored online.

**Step 1**

> **Press any button on the mask.** The Wi-Fi sleeps after a few minutes without
> use. A press wakes it, and that is what the button below needs.

**CTA**

> Open the panel

**CTA footnote**

> Your browser may warn that `echoes.local` is not secure. That is expected: it
> is your device on your own network, not a website. The warning is not an error
> and there is nothing to fix.

**Help intro**

> Didn't open?

**Help items**

> **A track is playing from the card.** While the SD player runs, the radio is
> off. Stop playback, then wake the mask and try again.
>
> **You are on a different network.** Phone and mask must be on the same Wi-Fi.
> Guest networks often block devices from seeing each other.
>
> **A VPN is on.** VPNs do not pass the local multicast that `.local` names
> need. Turn it off for a minute.
>
> **You are on Android.** Some Android browsers cannot resolve `.local` at all.
> Use the address instead, below.

**Finding the address** (`<details>`, closed by default)

> The mask also answers on a plain IP address.
>
> - Your router's list of connected devices should show it as `echoes`. The
>   address looks like `192.168.0.42`.
> - Open `http://` followed by that address, on the same Wi-Fi.
>
> The address can change when the router restarts. The name `echoes.local` is
> the one that survives.

**Setting up a new unit** (`<details>`, closed)

> A mask that has never joined a network opens its own hotspot, `Echoes of
> Termina`. Join it, and the setup page should open by itself. If it does not,
> open `http://192.168.4.1`.
>
> That hotspot has no internet, so this page will not load while you are on it.
> Read these steps first.

**Footer**

> Echoes of Termina · `go-horse.dev`

---

## 7. Visual direction

Match the on-device console, so the jump from this page to the panel feels like
one product. The console palette, taken from the firmware CSS:

| Role | Value |
|---|---|
| Background | `#0d0d0d` |
| Raised surface | `#1e1e1e` |
| Border | `#333` / `#444` |
| Body text | `#ddd` |
| Muted text | `#aaa` |
| Accent (links, focus, CTA) | `#99ddff`, secondary `#88ccee` |
| Warning | `#cc9a33` |
| Success | `#4c4` |

- Dark only. No light theme, no theme toggle.
- System font stack. No webfonts, no icon fonts.
- Max width 34rem, centred, generous vertical rhythm.
- The CTA is the only high-emphasis element on the page. The accent colour is
  for that, links and focus rings, not for decoration.
- No glow, no particles, no mask illustrations, no stock imagery. The product is
  a physical mask; a web page that looks like a game menu undercuts it.
- No animation beyond a hover/focus transition. Respect
  `prefers-reduced-motion`.

---

## 8. Technical requirements

- One `index.html`, self-contained. Inline CSS. No build step, no bundler, no
  framework, no dependency.
- Total transfer under 40 KB. Zero requests to third parties: no CDN, no fonts,
  no analytics, no cookie, no external image.
- The CTA is a plain anchor: `<a href="http://echoes.local/">Open the panel</a>`.
  Absolute URL, same tab, no `target="_blank"`, no click handler, no
  `location.assign`. It must work with JavaScript disabled, and a failed
  navigation must leave this page in history so Back returns to the help.
- **No automatic redirect to the device.** Ever.
- `<meta name="robots" content="noindex, nofollow">`. This is not a search
  landing page.
- `<meta name="theme-color" content="#0d0d0d">`, `<html lang="en">`.
- Responsive from 320 px up, no horizontal scroll, no fixed heights.
- Semantic headings in order. If the QR artwork appears on the page at all, give
  it real alternative text naming the URL, not "QR code".
- Focus states visible and at 3:1 against the background. Tap targets at least
  44 px.

### The QR artwork

The artist file is `Hardware/PCBs/Marajoara_V3/gohorse_qrcode.svg` (121 mm
square, single path, Inkscape source). It is the artwork of record for the
printed sticker. If the page displays a QR, embed that exact file and do not
regenerate the pattern with any library: a second QR that decodes to the same
string but looks different reads as a different product. Displaying it is
optional; a visitor is already on the page.

---

## 9. Acceptance checks

Ship when all of these pass:

1. Phone on the same Wi-Fi, mask awake, scan the sticker: the page loads, one tap
   opens the console.
2. Mask asleep: the page still loads, and a reader who follows step 1 gets in on
   the next tap.
3. Mask awake but `.local` broken: the "Finding the address" path ends at a
   working panel.
4. JavaScript disabled: the CTA and all help text remain usable.
5. 320 px width: no horizontal scroll, nothing clipped, CTA on one line.
6. Keyboard only: Tab reaches the CTA, Enter follows it, focus ring visible.
7. Network panel: exactly one request (the document). No third-party hosts.
8. Screen reader pass: the steps are read in order, each step is a heading or
   clearly associated with one.
9. Text contrast 4.5:1 or better everywhere, 3:1 for large text.
10. No text on the page claims a feature from section 4.

---

## 10. Out of scope

- Provisioning help for the AP case is duplicated here only as a pointer. The
  device's own page at `192.168.4.1` is the authoritative setup surface, because
  it is the only one that loads without internet.
- Firmware download and update flows.
- Anything server-side beyond the redirect rule in section 11. The page itself is
  static.
- Localisation. English only, matching the console.

---

## 11. Where the QR points (decided 2026-12-24)

The printed code always encodes `https://go-horse.dev/echoes`. The domain is ours, on
Cloudflare, so the destination can change at any time without touching a board.

| Rule | Value |
|---|---|
| Default | The docs: this landing page |
| Easter egg | About **1 scan in 20** goes to the Rick Roll instead |
| Redirect type | **302 (temporary), never 301.** Browsers can remember a 301, which would pin a phone to one destination |
| Caching | `Cache-Control: no-store` on the redirect, so every scan is a new draw |

- The draw needs a small Cloudflare Worker on `/echoes`; a plain redirect rule cannot
  pick at random.
- The page the Worker sends people to needs its own path, or the redirect loops.
- Keep no record of who got it. Whoever does will never convince the others.
