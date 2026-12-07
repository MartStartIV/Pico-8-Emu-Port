<div align="center">

  <h1>🕹️ PICO-8 Emu Port (TreeFrogUI Edition)</h1>
  
  <p>
    <strong>An enhanced, high-performance standalone PICO-8 port engineered for retro handheld clone consoles running TreeFrogUI and compatible environments.</strong>
  </p>

  <!-- Badges / Insignias -->
  <p>
    <code>🟢 Version 1.01</code> &nbsp;•&nbsp;
    <a href="https://github.com/MartStartIV/Applications-for-PICO-8" target="_blank"><code>🎮 PICO-8 APPS</code></a> &nbsp;•&nbsp;
    <a href="https://github.com/tzubertowski/TreeFrogUI" target="_blank"><code>🐸 TreeFrogUI</code></a> &nbsp;•&nbsp;
    <a href="https://github.com/MartStartIV/Pico-8-Emu-Port/blob/main/LICENSE" target="_blank"><code>⚖️ License GPL-3.0</code></a>
  </p>

  <p>
    <a href="#-key-features--enhancements">Features</a> •
    <a href="#-supported-devices--systems">Compatibility</a> •
    <a href="#-dual-support-ecosystem">Applications</a> •
    <a href="#-credits--development">Credits</a> •
    <a href="#-version-history--changelog">Changelog</a>
  </p>

</div>

<hr />

<h2>📖 Overview</h2>
<p>
  <strong>PICO-8 Emu Port</strong> is an alternative, standalone application port designed to run your <code>.p8</code> cartridges directly on retro handheld clone consoles. Built specifically to overcome the technical limitations of traditional Libretro cores, this port upgrades the underlying execution engine, dramatically expands save-data storage, and unlocks native file-exporting capabilities—providing a smoother and more versatile experience for both games and complex utility applications.
</p>

<blockquote>
  <strong>⚠️ System Requirement:</strong> Requires <strong>TreeFrogUI</strong> (or a custom firmware/frontend with native support for TreeFrogUI ports) to launch and operate properly.
</blockquote>

<h2 id="-key-features--enhancements">🚀 Key Features & Enhancements</h2>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3 align="center">🧠 Modernized Lua Engine</h3>
      <p>
        Powered by newer versions of <strong>Lua</strong> compared to standard emulation cores. This delivers superior execution speed, better memory management, and enhanced stability when running demanding scripts and complex applications.
      </p>
    </td>
    <td width="50%" valign="top">
      <h3 align="center">💾 Massive ~1MB <code>csdata</code> Storage</h3>
      <p>
        Breaks past the traditional <strong>520-byte</strong> (64-block) limit of standard Libretro cores. This port expands <code>csdata</code> storage capacity to nearly <strong>1 MB</strong>, allowing games and apps to save extensive records, dictionaries, custom themes, and user progress without aggressive compression limits.
      </p>
    </td>
  </tr>
  <tr>
    <td width="50%" valign="top">
      <h3 align="center">📄 Native <code>.txt</code> File Export</h3>
      <p>
        Enables full functional support for exporting external <code>.txt</code> files directly from PICO-8 cartridges. Ideal for note-taking tools, game trackers, logs, and productivity apps that require external data backups.
      </p>
    </td>
    <td width="50%" valign="top">
      <h3 align="center">⚡ Performance & Compatibility</h3>
      <p>
        Engineered with hardware-level optimizations that boost frame rates, reduce input latency, and maximize compatibility across a wide variety of <code>.p8</code> games and homebrew utilities.
      </p>
    </td>
  </tr>
</table>

<h2 id="-supported-devices--systems">🎮 Supported Devices & Systems</h2>
<p>
  This port is specifically tailored for budget and clone retro handheld consoles running <strong>TreeFrogUI</strong> or compatible port-capable frontends, including:
</p>

<ul>
  <li><strong>R36HD</strong></li>
  <li><strong>R36SX</strong> (and compatible hardware clones)</li>
  <li><strong>SF3000</strong></li>
  <li>Other handheld devices utilizing <strong>SwitchFrogUI</strong>, <strong>H.OS</strong>, or <strong>TreeFrogUI</strong> port architectures.</li>
</ul>
<h2 id="-dual-support-ecosystem">🔗 Dual-Support Ecosystem</h2>
<p>
  One of the primary goals behind creating <strong>PICO-8 Emu Port</strong> is to unlock the full potential of homebrew productivity tools and utilities on handheld consoles. 
</p>
<p>
  All utilities hosted in the <a href="https://github.com/MartStartIV/Applications-for-PICO-8"><strong>Applications-for-PICO-8</strong></a> repository (such as <em>Calculator Xtree</em>, <em>Add Notes Xtree</em>, and <em>Counter Games Xtree</em>) are transitioning to a <strong>Dual-Support Architecture</strong>. This guarantees seamless execution across both:
</p>
<ul>
  <li>✅ <strong>PICO-8 Emu Port</strong> (Unlocking expanded ~1MB storage, <code>.txt</code> exports, and enhanced speed)</li>
  <li>✅ <strong><code>picante8_libretro.so</code></strong> (Maintaining backwards compatibility with standard Libretro setups)</li>
</ul>

<!-- Puedes descomentar este bloque cuando subas capturas de pantalla a una carpeta /assets -->
<!--
<h2>📸 Screenshots</h2>
<p align="center">
  <img src="https://githubusercontent.com" width="45%" alt="Screenshot 1" />
  <img src="https://githubusercontent.com" width="45%" alt="Screenshot 2" />
</p>
-->

<h2 id="-credits--development">👥 Credits & Development</h2>
<table>
  <tr>
    <td width="50%" align="center">
      <h3>🛠️ Lead Developer</h3>
      <p><strong>Jose Silva</strong></p>
      <p><sub>Core architecture, Lua engine upgrades, ~1MB <code>csdata</code> implementation, <code>.txt</code> export system, and port compilation.</sub></p>
    </td>
    <td width="50%" align="center">
      <h3>🧪 Testing, QA & Feature Design</h3>
      <p><a href="https://github.com/MartStartIV"><strong>MartStartIV</strong></a></p>
      <p><sub>Extensive hardware testing on clone consoles, feature proposals, compatibility benchmarking, and PICO-8 app integration.</sub></p>
    </td>
  </tr>
</table>

<hr />

<h2 id="-version-history--changelog">📋 Version History & Changelog</h2>
<p>
  Click below to expand the release notes and track ongoing improvements to the port:
</p>

<!-- Sección desplegable para mantener limpia la página a medida que agregues versiones -->
<details open>
  <summary><strong>🟢 Version 1.01 (Initial Public Release) — Current</strong></summary>
  <br />
  <ul>
    <li><strong>Initial Port Release:</strong> First public build of the standalone PICO-8 port tailored for <strong>TreeFrogUI</strong> and compatible systems (R36HD, R36SX, SF3000, etc.).</li>
    <li><strong>Upgraded Lua Runtime:</strong> Integrated newer Lua versions to improve script execution efficiency and overall stability.</li>
    <li><strong>Expanded <code>csdata</code> Storage (~1 MB):</strong> Increased persistent cartridge save capacity from the legacy 520-byte (64-block) limit up to nearly 1 MB.</li>
    <li><strong><code>.txt</code> File Export Support:</strong> Added functional text file generation for PICO-8 applications and games requiring external data export.</li>
    <li><strong>Broad <code>.p8</code> Compatibility & Performance:</strong> Optimized rendering and execution pipelines for smoother gameplay and enhanced compatibility across multiple <code>.p8</code> cartridges.</li>
  </ul>
</details>

<!-- Plantilla lista para cuando quieras agregar la versión 1.02 en el futuro:
<details>
  <summary><strong>🔵 Version 1.02</strong></summary>
  <br />
  <ul>
    <li>Describe improvement 1 here...</li>
    <li>Describe improvement 2 here...</li>
  </ul>
</details>
-->

<br />

<div align="center">
  <sub>Developed & tested for the PICO-8 & TreeFrogUI Handheld Ecosystem • Licensed under GPL-3.0</sub>
</div>

> [!IMPORTANT]
> **📦 Source Code Availability:** The C/C++ source code for this port (developed by Jose Silva) is currently being organized for public release and will be uploaded to this repository or linked directly as soon as possible in compliance with the GPL-3.0 license.

<br />

<div align="center">
  <sub>Developed & tested for the PICO-8 & TreeFrogUI Handheld Ecosystem • Licensed under GPL-3.0</sub>
</div>
