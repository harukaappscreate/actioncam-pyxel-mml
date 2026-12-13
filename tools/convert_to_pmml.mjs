#!/usr/bin/env node
// Converts .s3m / .mid / Pyxel .py / raw .mml into zero-copy .pmml binary banks
// matching PyMmlFileHeader in src/pyxel_mml.h.
// Uses the MIT-licensed parsers from harukaappscreate/cardputer-pyxel-mml.

import fs from "node:fs";
import path from "node:path";
import { pathToFileURL, fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const VENDOR = path.join(__dirname, "vendor");

const { parseS3m, isS3mBytes } = await import(pathToFileURL(path.join(VENDOR, "s3m_parser.js")).href);
const { parseMidi, recommendPyxelTrackConfig } = await import(pathToFileURL(path.join(VENDOR, "midi_parser.js")).href);
const { convertMidiToMml } = await import(pathToFileURL(path.join(VENDOR, "mml_converter.js")).href);
const {
  createDefaultTones,
  parseMml,
  getCommandsDurationSec,
  DEFAULT_CHANNEL_GAIN,
} = await import(pathToFileURL(path.join(VENDOR, "pyxel_audio_engine.js")).href);

const MAX_VOICES = 24;
const PMML_MAGIC = 0x4C4D4D50; // "PMML" little-endian
const PMML_VERSION = 1;

const OP = {
  Tempo: 1,
  Quantize: 2,
  Tone: 3,
  Volume: 4,
  Transpose: 5,
  Detune: 6,
  Envelope: 7,
  EnvelopeSet: 8,
  Vibrato: 9,
  VibratoSet: 10,
  Glide: 11,
  GlideSet: 12,
  Note: 13,
  Rest: 14,
  RepeatStart: 15,
  RepeatEnd: 16,
};

function clampI16(v) {
  return Math.max(-32768, Math.min(32767, Math.round(v)));
}

function sanitizeAscii(raw, fallback, maxLen) {
  const cleaned = String(raw || fallback)
    .replace(/\.[^.]+$/, "")
    .replace(/[^\x20-\x7e]/g, " ")
    .replace(/\s+/g, " ")
    .trim()
    .slice(0, maxLen);
  return cleaned || fallback;
}

function parsePyxelPythonSong(text, fileName) {
  const tones = createDefaultTones(true);
  const byId = new Map(tones.map((t) => [t.id, { ...t }]));
  const ensureTone = (id) => {
    if (!byId.has(id)) {
      byId.set(id, { id, name: `Custom ${id}`, mode: 0, sample_bits: 4, wavetable: [0], gain: 0.5, custom: true });
    }
    return byId.get(id);
  };

  for (const line of String(text || "").split(/\r?\n/)) {
    let m;
    if ((m = line.match(/_t(\d+)\.mode\s*=\s*(\d+)/))) ensureTone(Number(m[1])).mode = Number(m[2]);
    else if ((m = line.match(/_t(\d+)\.sample_bits\s*=\s*(\d+)/))) ensureTone(Number(m[1])).sample_bits = Number(m[2]);
    else if ((m = line.match(/_t(\d+)\.gain\s*=\s*([0-9.+-]+)/))) ensureTone(Number(m[1])).gain = Number(m[2]);
    else if ((m = line.match(/_t(\d+)\.wavetable\[:\]\s*=\s*list\(base64\.b64decode\("([^"]+)"\)\)/))) {
      ensureTone(Number(m[1])).wavetable = Array.from(Buffer.from(m[2], "base64"));
    } else if ((m = line.match(/_t(\d+)\.wavetable\[:\]\s*=\s*\[([^\]]*)\]/))) {
      ensureTone(Number(m[1])).wavetable = m[2].split(",").map((x) => Number(x.trim())).filter(Number.isFinite);
    }
  }

  let gain = 0.2;
  const gm = text.match(/_gain\s*=\s*([0-9.+-]+)/);
  if (gm && Number.isFinite(Number(gm[1]))) gain = Math.max(0.05, Math.min(0.6, Number(gm[1])));

  const chMap = new Map();
  const mmlRe = /pyxel\.sounds\[(\d+)\]\.mml\("((?:[^"\\]|\\.)*)"\)(?:\s*#\s*CH\d+:\s*(.*))?/g;
  let mm;
  while ((mm = mmlRe.exec(text)) !== null) {
    const idx = Number(mm[1]);
    const unescaped = mm[2].replace(/\\"/g, '"').replace(/\\\\/g, "\\");
    const label = sanitizeAscii(mm[3] || `CH${idx + 1}`, `CH${idx + 1}`, 9);
    chMap.set(idx, { label, mml: unescaped });
  }
  const channels = [...chMap.entries()].sort((a, b) => a[0] - b[0]).slice(0, MAX_VOICES).map(([, c]) => c);
  if (channels.length === 0) throw new Error("No pyxel.sounds[i].mml(...) found in Python file");

  const maxToneId = Math.max(6, ...byId.keys());
  const toneArr = [];
  for (let i = 0; i <= maxToneId; i++) {
    toneArr.push(byId.get(i) || { id: i, mode: 0, sample_bits: 4, wavetable: [0], gain: 0.5 });
  }
  return {
    title: sanitizeAscii(fileName, "PYXEL PY SONG", 19),
    gain,
    tones: toneArr,
    channels,
  };
}

function parseRawMmlSong(text, fileName) {
  const lines = String(text || "")
    .split(/\r?\n/)
    .map((l) => l.trim())
    .filter((l) => l && !l.startsWith("#") && !l.startsWith("//") && !l.startsWith(";"));
  if (lines.length === 0) throw new Error("No MML lines found");
  const channels = lines.slice(0, MAX_VOICES).map((mml, idx) => {
    parseMml(mml);
    return { label: `CH${idx + 1}`, mml };
  });
  return {
    title: sanitizeAscii(fileName, "MML SONG", 19),
    gain: Math.max(0.14, Number((0.25 * Math.sqrt(4 / Math.max(4, channels.length))).toFixed(3))),
    tones: createDefaultTones(true),
    channels,
  };
}

function convertFileToSong(filePath, opts) {
  const bytes = fs.readFileSync(filePath);
  const fileName = path.basename(filePath);
  const lower = fileName.toLowerCase();
  const budget = Math.max(4, Math.min(MAX_VOICES, Number(opts.channels) || 16));

  if (lower.endsWith(".s3m") || isS3mBytes(bytes)) {
    const parsed = parseS3m(bytes, fileName);
    const trackConfigs = parsed.tracks.map((t) => recommendPyxelTrackConfig(t, budget));
    const converted = convertMidiToMml(parsed, trackConfigs, {
      channelBudget: budget,
      quantizeGrid: 12,
      startBar: 1,
      endBar: parsed.totalBars,
      tempoScale: 1.0,
      gate: 88,
      useVelocity: false,
      autoVolumeBalance: true,
      s3mWavetableMode: opts.mode !== "chiptune",
      s3mFullMmlSampleMode: opts.mode === "fullmml",
      s3mSampleRateMode: "auto",
    });
    return {
      title: sanitizeAscii(parsed.name || fileName, "S3M SONG", 19),
      gain: Number(converted.recommendedGain || DEFAULT_CHANNEL_GAIN || 0.2),
      tones: converted.tones || createDefaultTones(true),
      channels: (converted.channels || []).slice(0, MAX_VOICES).map((ch, idx) => ({
        label: sanitizeAscii(ch.label || `CH${idx + 1}`, `CH${idx + 1}`, 9),
        mml: ch.mml,
      })),
    };
  }

  if (lower.endsWith(".mid") || lower.endsWith(".midi") ||
      (bytes.length >= 4 && bytes[0] === 0x4d && bytes[1] === 0x54 && bytes[2] === 0x68 && bytes[3] === 0x64)) {
    const parsed = parseMidi(bytes, fileName);
    const trackConfigs = parsed.tracks.map((t) => recommendPyxelTrackConfig(t, budget));
    const converted = convertMidiToMml(parsed, trackConfigs, {
      channelBudget: budget,
      quantizeGrid: 12,
      startBar: 1,
      endBar: parsed.totalBars,
      tempoScale: 1.0,
      gate: 88,
      useVelocity: true,
      autoVolumeBalance: true,
    });
    return {
      title: sanitizeAscii(parsed.name || fileName, "MIDI SONG", 19),
      gain: Number(converted.recommendedGain || DEFAULT_CHANNEL_GAIN || 0.2),
      tones: converted.tones || createDefaultTones(true),
      channels: (converted.channels || []).slice(0, MAX_VOICES).map((ch, idx) => ({
        label: sanitizeAscii(ch.label || `CH${idx + 1}`, `CH${idx + 1}`, 9),
        mml: ch.mml,
      })),
    };
  }

  const text = bytes.toString("utf8");
  if (lower.endsWith(".py") || /pyxel\.sounds\[\d+\]\.mml\(/.test(text)) {
    return parsePyxelPythonSong(text, fileName);
  }
  return parseRawMmlSong(text, fileName);
}

function quantizeToneI8(tone) {
  if (!tone || tone.mode !== 0 || !tone.wavetable || tone.wavetable.length === 0) return [];
  const bits = Math.max(1, Math.min(16, tone.sample_bits || 4));
  const maxSample = (1 << bits) - 1;
  const out = [];
  for (let i = 0; i < tone.wavetable.length; i++) {
    const raw = Math.min(Math.max(0, tone.wavetable[i] | 0), maxSample);
    const norm = (raw / maxSample) * 2.0 - 1.0;
    const v = Math.round(norm * 127);
    out.push(Math.max(-127, Math.min(127, v)));
  }
  return out;
}

function packSongsToPmml(songs) {
  const allWf = [];
  const allTones = [];
  const allEnvSegs = [];
  const allCmds = [];
  const allChannels = [];
  const songMeta = [];

  for (const song of songs) {
    const tonePoolStart = allTones.length;
    const tonesList = song.tones && song.tones.length > 0 ? song.tones : createDefaultTones(true);
    const parsedChannels = (song.channels || []).slice(0, MAX_VOICES).map((ch) => {
      const cmds = parseMml(ch.mml);
      const dur = getCommandsDurationSec(cmds) || 0;
      return { label: sanitizeAscii(ch.label || "CH", "CH", 9), cmds, dur };
    });

    const usedToneIds = new Set([0, 1, 2, 3]);
    for (const pc of parsedChannels) {
      for (const c of pc.cmds) {
        if (c.type === "Tone") usedToneIds.add(c.tone);
      }
    }

    const localToGlobalTone = new Map();
    for (let tid = 0; tid < tonesList.length; tid++) {
      if (!usedToneIds.has(tid)) continue;
      const t = tonesList[tid] || tonesList[0];
      const wfOff = allWf.length;
      const wfBytes = quantizeToneI8(t);
      for (const b of wfBytes) allWf.push(b);
      localToGlobalTone.set(tid, allTones.length - tonePoolStart);
      allTones.push({
        wfOff,
        wfLen: wfBytes.length,
        mode: t.mode & 0xff,
        gainFixed: clampI16((t.gain ?? 1.0) * 16384),
      });
    }

    const chStart = allChannels.length;
    let songDur = 0;
    for (const pc of parsedChannels) {
      if (pc.dur > songDur) songDur = pc.dur;
      const cmdStart = allCmds.length;
      for (const c of pc.cmds) {
        switch (c.type) {
          case "Tempo":
            allCmds.push([OP.Tempo, 0, c.clocksPerTick & 0xffff, (c.clocksPerTick >>> 16) & 0xffff, 0]);
            break;
          case "Quantize":
            allCmds.push([OP.Quantize, 0, clampI16(c.gateRatio * 1000), 0, 0]);
            break;
          case "Tone":
            allCmds.push([OP.Tone, 0, localToGlobalTone.get(c.tone) ?? 0, 0, 0]);
            break;
          case "Volume":
            allCmds.push([OP.Volume, 0, clampI16(c.level * 16384), 0, 0]);
            break;
          case "Transpose":
            allCmds.push([OP.Transpose, 0, clampI16(c.semitoneOffset), 0, 0]);
            break;
          case "Detune":
            allCmds.push([OP.Detune, 0, clampI16(c.semitoneOffset * 100), 0, 0]);
            break;
          case "Envelope":
            allCmds.push([OP.Envelope, c.slot & 255, 0, 0, 0]);
            break;
          case "EnvelopeSet": {
            const segStart = allEnvSegs.length;
            if (segStart > 0xffff) throw new Error("Too many @ENV segments (max 65535)");
            for (const [durTicks, lvl] of c.segments || []) {
              allEnvSegs.push([Math.min(0x7fffffff, Math.max(0, Math.round(durTicks))), clampI16(lvl * 16384)]);
            }
            allCmds.push([OP.EnvelopeSet, c.slot & 255, clampI16(c.initialLevel * 16384), segStart & 0xffff, c.segments.length]);
            break;
          }
          case "Vibrato":
            allCmds.push([OP.Vibrato, c.slot & 255, 0, 0, 0]);
            break;
          case "VibratoSet":
            allCmds.push([OP.VibratoSet, c.slot & 255, clampI16(c.delayTicks), clampI16(c.periodTicks), clampI16(c.semitoneDepth * 100)]);
            break;
          case "Glide":
            allCmds.push([OP.Glide, c.slot & 255, 0, 0, 0]);
            break;
          case "GlideSet":
            allCmds.push([
              OP.GlideSet,
              c.slot & 255,
              c.semitoneOffset === null ? 32767 : clampI16(c.semitoneOffset * 100),
              c.durationTicks === null ? -1 : clampI16(c.durationTicks),
              0,
            ]);
            break;
          case "Note": {
            const dur = Math.max(0, Math.round(c.durationTicks));
            allCmds.push([OP.Note, 0, clampI16(c.midiNote), dur & 0xffff, (dur >>> 16) & 0xffff]);
            break;
          }
          case "Rest": {
            const dur = Math.max(0, Math.round(c.durationTicks));
            allCmds.push([OP.Rest, 0, 0, dur & 0xffff, (dur >>> 16) & 0xffff]);
            break;
          }
          case "RepeatStart":
            allCmds.push([OP.RepeatStart, 0, 0, 0, 0]);
            break;
          case "RepeatEnd":
            allCmds.push([OP.RepeatEnd, 0, Math.min(32767, c.playCount | 0), 0, 0]);
            break;
        }
      }
      allChannels.push({ label: pc.label, cmdStart, cmdCount: allCmds.length - cmdStart });
    }

    songMeta.push({
      title: sanitizeAscii(song.title, "SONG", 19),
      gainFixed: clampI16((song.gain ?? 0.2) * 16384),
      toneOffset: tonePoolStart,
      toneCount: allTones.length - tonePoolStart,
      chStart,
      chCount: allChannels.length - chStart,
      durMs: Math.round(songDur * 1000),
    });
  }

  if (allEnvSegs.length === 0) allEnvSegs.push([0, 16384]);

  const waveCount = allWf.length;
  const wavePadded = (waveCount + 3) & ~3;
  const toneCount = allTones.length;
  const envCount = allEnvSegs.length;
  const cmdCount = allCmds.length;
  const chCount = allChannels.length;
  const songCount = songMeta.length;

  const totalBytes = 24 + wavePadded + toneCount * 12 + envCount * 8 + cmdCount * 8 + chCount * 20 + songCount * 36;
  const buf = Buffer.alloc(totalBytes, 0);
  let off = 0;

  // Header (24 B)
  buf.writeUInt32LE(PMML_MAGIC, off); off += 4;
  buf.writeUInt16LE(PMML_VERSION, off); off += 2;
  buf.writeUInt16LE(songCount, off); off += 2;
  buf.writeUInt32LE(waveCount, off); off += 4;
  buf.writeUInt16LE(toneCount, off); off += 2;
  buf.writeUInt16LE(envCount, off); off += 2;
  buf.writeUInt32LE(cmdCount, off); off += 4;
  buf.writeUInt16LE(chCount, off); off += 2;
  buf.writeUInt16LE(0, off); off += 2;

  // Wave pool
  for (let i = 0; i < waveCount; i++) buf.writeInt8(allWf[i], off + i);
  off += wavePadded;

  // Tone pool (12 B each)
  for (const t of allTones) {
    buf.writeUInt32LE(t.wfOff, off);
    buf.writeUInt32LE(t.wfLen, off + 4);
    buf.writeUInt8(t.mode & 0xff, off + 8);
    buf.writeUInt8(0, off + 9);
    buf.writeInt16LE(t.gainFixed, off + 10);
    off += 12;
  }

  // Env pool (8 B each)
  for (const [durTicks, targetFixed] of allEnvSegs) {
    buf.writeInt32LE(durTicks, off);
    buf.writeInt16LE(targetFixed, off + 4);
    buf.writeUInt16LE(0, off + 6);
    off += 8;
  }

  // Cmd pool (8 B each)
  for (const [op, d, a, b, c] of allCmds) {
    buf.writeUInt8(op & 0xff, off);
    buf.writeUInt8(d & 0xff, off + 1);
    buf.writeInt16LE(clampI16(a), off + 2);
    buf.writeUInt16LE(b & 0xffff, off + 4);
    buf.writeInt16LE(clampI16(c), off + 6);
    off += 8;
  }

  // Channel pool (20 B each)
  for (const ch of allChannels) {
    buf.write(ch.label.slice(0, 9), off, 9, "ascii");
    buf.writeUInt32LE(ch.cmdStart, off + 12);
    buf.writeUInt32LE(ch.cmdCount, off + 16);
    off += 20;
  }

  // Song list (36 B each)
  for (const s of songMeta) {
    buf.write(s.title.slice(0, 19), off, 19, "ascii");
    buf.writeInt16LE(s.gainFixed, off + 20);
    buf.writeUInt16LE(s.toneOffset, off + 22);
    buf.writeUInt16LE(s.toneCount, off + 24);
    buf.writeUInt16LE(s.chStart, off + 26);
    buf.writeUInt16LE(s.chCount, off + 28);
    buf.writeUInt16LE(0, off + 30);
    buf.writeUInt32LE(s.durMs, off + 32);
    off += 36;
  }

  return { buf, songMeta, waveCount, toneCount, envCount, cmdCount, chCount };
}

function main() {
  const args = process.argv.slice(2);
  let mode = "fullmml";
  let channels = 16;
  const positional = [];

  for (let i = 0; i < args.length; i++) {
    if (args[i] === "--mode" && i + 1 < args.length) mode = args[++i];
    else if (args[i] === "--channels" && i + 1 < args.length) channels = Number(args[++i]);
    else positional.push(args[i]);
  }

  if (positional.length < 2) {
    console.error("Usage: convert_to_pmml.mjs [--mode fullmml|chiptune] [--channels N] <out.pmml> <in1> [in2 ...]");
    process.exit(1);
  }

  const outPath = positional[0];
  const inputs = positional.slice(1);
  const songs = inputs.map((p) => convertFileToSong(p, { mode, channels }));
  const packed = packSongsToPmml(songs);

  fs.mkdirSync(path.dirname(path.resolve(outPath)), { recursive: true });
  fs.writeFileSync(outPath, packed.buf);

  console.log(`PMML written: ${outPath} (${packed.buf.length} bytes = ${(packed.buf.length / 1024).toFixed(1)} KiB, mode=${mode})`);
  for (const s of packed.songMeta) {
    console.log(`  - "${s.title}"  ch=${s.chCount}  tones=${s.toneCount}  dur=${(s.durMs / 1000).toFixed(2)}s`);
  }
  console.log(`  pools: wave=${packed.waveCount}B, tones=${packed.toneCount}, env=${packed.envCount}, cmds=${packed.cmdCount}`);
}

main();
