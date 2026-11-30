// wyytracker Cloudflare Worker
//
// The client only uploads raw playback state (title / artist / position ...).
// Lyrics are fetched and parsed here, server-side.
//
//   POST /update : client pushes playback state
//   GET  /state  : returns state + lyrics (for the website)

export interface Env {
  AUTH_TOKEN: string;
  ASSETS?: {fetch(request: Request): Promise<Response>};
  PLAYBACK: DurableObjectNamespace;
}

const CORS = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Headers": "Authorization, Content-Type",
  "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
} as const;

interface PlaybackData {
  device_id: string;
  song_id: string;
  title: string;
  artist: string;
  album: string;
  cover_url: string;
  status: string;
  position_ms: number;
  duration_ms: number;
  updated_at: number;
  received_at?: number;
}

interface LyricLine {
  t: string;
  tr: string;
  time: number;
}

/* Parse LRC text. Handles both "mm:ss.xx" and "mm:ss:xx" fraction separators. */
function parseLrc(text: string): Array<{ time: number; text: string }> {
  const out: Array<{ time: number; text: string }> = [];
  const re = /\[(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?\]/g;
  for (const raw of text.split("\n")) {
    const stamps = [...raw.matchAll(re)];
    if (stamps.length === 0) continue;
    const lyric = raw.slice(raw.lastIndexOf("]") + 1).trim();
    if (!lyric) continue;
    for (const m of stamps) {
      const min = parseInt(m[1], 10);
      const sec = parseInt(m[2], 10);
      let frac = 0;
      if (m[3]) {
        frac = parseInt(m[3], 10) * Math.pow(10, 3 - m[3].length);
      }
      out.push({ time: min * 60000 + sec * 1000 + frac, text: lyric });
    }
  }
  return out.sort((a, b) => a.time - b.time);
}

const NETEASE_HEADERS = {
  "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36",
  "Referer": "https://music.163.com/",
} as const;

async function fetchLyrics(songId: string): Promise<LyricLine[]> {
  if (!songId) return [];
  const url = `https://music.163.com/api/song/lyric?id=${encodeURIComponent(songId)}&lv=1&kv=1&tv=-1`;
  const resp = await fetch(url, { headers: NETEASE_HEADERS, signal: AbortSignal.timeout(6000) });
  if (!resp.ok) return [];
  const data = (await resp.json()) as { lrc?: { lyric?: string }; tlyric?: { lyric?: string } };
  const orig = parseLrc(data.lrc?.lyric ?? "");
  const trans = parseLrc(data.tlyric?.lyric ?? "");
  return orig.map((o) => {
    const match = trans.find((t) => t.time === o.time && t.text);
    return { t: o.text, tr: match?.text ?? "", time: o.time };
  });
}

/* Search NetEase by title + artist and return the best-matching song id. */
async function searchSong(title: string, artist: string): Promise<string | null> {
  const q = `${title} ${artist}`.trim();
  if (!q) return null;
  const url = `https://music.163.com/api/cloudsearch/pc?s=${encodeURIComponent(q)}&type=1&limit=10`;
  const resp = await fetch(url, { headers: NETEASE_HEADERS, signal: AbortSignal.timeout(6000) });
  if (!resp.ok) return null;
  const data = (await resp.json()) as {
    result?: { songs?: Array<{ id: number; name: string; ar?: Array<{ name: string }> }> };
  };
  const songs = data.result?.songs ?? [];
  if (songs.length === 0) return null;
  const exact = songs.find(
    (s) => (s.name || "").toLowerCase() === title.toLowerCase() &&
      (s.ar?.[0]?.name || "").toLowerCase() === artist.toLowerCase()
  );
  const nameMatch = songs.find((s) => (s.name || "").toLowerCase() === title.toLowerCase());
  return String((exact ?? nameMatch ?? songs[0]).id);
}

function validPlayback(value: unknown): value is PlaybackData {
  if (!value || typeof value !== "object" || Array.isArray(value)) return false;
  const data = value as Record<string, unknown>;
  const limits: Record<string, number> = {device_id: 64, song_id: 32, title: 256, artist: 256, album: 256, cover_url: 512, source: 32};
  for (const [key, max] of Object.entries(limits)) {
    if (data[key] !== undefined && (typeof data[key] !== "string" || new TextEncoder().encode(data[key] as string).length > max)) return false;
  }
  return ["playing", "paused", "stopped", "unknown"].includes(data.status as string) &&
    ["position_ms", "duration_ms", "updated_at"].every(key => typeof data[key] === "number" && Number.isFinite(data[key]) && (data[key] as number) >= 0);
}

function trackKey(data: PlaybackData | undefined): string {
  return JSON.stringify([data?.song_id, data?.title, data?.artist, data?.status === "stopped"]);
}

export class PlaybackState {
  private state: DurableObjectState;
  private current: PlaybackData | undefined;
  private lyrics: LyricLine[] = [];
  private generation = 0;
  private clients = new Map<ReadableStreamDefaultController<Uint8Array>, ReturnType<typeof setInterval>>();

  constructor(state: DurableObjectState) {
    this.state = state;
    state.blockConcurrencyWhile(async () => {
      const stored = await state.storage.get(["current", "lyrics"]);
      this.current = stored.get("current") as PlaybackData | undefined;
      this.lyrics = (stored.get("lyrics") as LyricLine[] | undefined) ?? [];
    });
  }

  private payload(): string {
    return JSON.stringify({ ...this.current, lyrics: this.lyrics });
  }

  private removeClient(controller: ReadableStreamDefaultController<Uint8Array>) {
    clearInterval(this.clients.get(controller));
    this.clients.delete(controller);
  }

  private broadcast() {
    const bytes = new TextEncoder().encode(`data: ${this.payload()}\n\n`);
    for (const controller of this.clients.keys()) {
      try { controller.enqueue(bytes); }
      catch { this.removeClient(controller); }
    }
  }

  private async loadLyrics(songId: string, generation: number) {
    try {
      const lyrics = await fetchLyrics(songId);
      if (generation !== this.generation) return;
      this.lyrics = lyrics;
      await this.state.storage.put("lyrics", lyrics);
      this.broadcast();
    } catch {}
  }

  private sse(): Response {
    let controller: ReadableStreamDefaultController<Uint8Array>;
    const stream = new ReadableStream<Uint8Array>({
      start: c => {
        controller = c;
        c.enqueue(new TextEncoder().encode(`data: ${this.payload()}\n\n`));
        this.clients.set(c, setInterval(() => {
          try { c.enqueue(new TextEncoder().encode(": ping\n\n")); }
          catch { this.removeClient(c); }
        }, 15000));
      },
      cancel: () => this.removeClient(controller),
    });
    return new Response(stream, {headers: {...CORS, "content-type": "text/event-stream", "cache-control": "no-cache"}});
  }

  async fetch(request: Request): Promise<Response> {
    const url = new URL(request.url);
    if (url.pathname === "/events" && request.method === "GET") return this.sse();
    if (request.method === "POST" && url.pathname === "/update") {
      let data: PlaybackData;
      try { data = await request.json(); }
      catch { return new Response("invalid JSON", {status: 400}); }
      if (!validPlayback(data)) return new Response("invalid state", {status: 400});
      data.received_at = Date.now();
      const changed = trackKey(this.current) !== trackKey(data);
      this.current = data;
      if (changed) { ++this.generation; this.lyrics = []; }
      const generation = this.generation;
      await this.state.storage.put({current: data, lyrics: this.lyrics});
      this.broadcast();
      if (changed && data.song_id && data.status !== "stopped") {
        this.state.waitUntil(this.loadLyrics(data.song_id, generation));
      }
      return Response.json({ok: true});
    }
    if (request.method === "GET" && url.pathname === "/state") {
      return new Response(this.payload(), {headers: {...CORS, "content-type": "application/json"}});
    }
    return new Response("method not allowed", {status: 405});
  }
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    const url = new URL(request.url);

    if (request.method === "OPTIONS") {
      return new Response(null, { headers: CORS });
    }

    if (url.pathname === "/lyrics" && request.method === "GET") {
      const title = url.searchParams.get("title") || "";
      const artist = url.searchParams.get("artist") || "";
      try {
        const songId = await searchSong(title, artist);
        const lyrics = songId ? await fetchLyrics(songId) : [];
        return Response.json({lines: lyrics}, {headers: CORS});
      } catch { return Response.json({lines: []}, {status: 502, headers: CORS}); }
    }

    if (url.pathname === "/update" && request.method === "POST") {
      /* Auth is optional: only enforced when AUTH_TOKEN is set. */
      if (env.AUTH_TOKEN) {
        const auth = request.headers.get("Authorization");
        if (auth !== `Bearer ${env.AUTH_TOKEN}`) {
          return new Response(JSON.stringify({ error: "unauthorized" }), {
            status: 401,
            headers: { ...CORS, "content-type": "application/json" },
          });
        }
      }

      let body: PlaybackData;
      try {
        const raw = await request.text();
        if (new TextEncoder().encode(raw).length > 16384) return Response.json({error: "too large"}, {status: 413, headers: CORS});
        body = JSON.parse(raw);
      } catch { return Response.json({error: "invalid JSON"}, {status: 400, headers: CORS}); }
      if (!validPlayback(body)) return Response.json({error: "invalid state"}, {status: 400, headers: CORS});
      const deviceId = body.device_id || "default";

      const id = env.PLAYBACK.idFromName(deviceId);
      const stub = env.PLAYBACK.get(id);
      const forwarded = new Request("https://do/update", {
        method: "POST",
        body: JSON.stringify(body),
      });
      const resp = await stub.fetch(forwarded);
      return new Response(resp.body, { status: resp.status, headers: {...CORS, "content-type": "application/json"} });
    }

    if (url.pathname === "/state" && request.method === "GET") {
      const deviceId = url.searchParams.get("device") || "default";
      const id = env.PLAYBACK.idFromName(deviceId);
      const stub = env.PLAYBACK.get(id);
      const resp = await stub.fetch("https://do/state");
      return new Response(resp.body, {
        status: resp.status,
        headers: { ...CORS, "content-type": "application/json" },
      });
    }

    if (url.pathname === "/events" && request.method === "GET") {
      const deviceId = url.searchParams.get("device") || "default";
      const id = env.PLAYBACK.idFromName(deviceId);
      const stub = env.PLAYBACK.get(id);
      const resp = await stub.fetch("https://do/events");
      return new Response(resp.body, {
        status: resp.status,
        headers: {
          ...CORS,
          "content-type": resp.headers.get("content-type") || "text/event-stream",
          "cache-control": "no-cache",
        },
      });
    }

    if (request.method === "GET" && env.ASSETS) {
      if (url.pathname === "/") url.pathname = "/remote.html";
      return env.ASSETS.fetch(new Request(url, request));
    }

    return new Response(JSON.stringify({ error: "not found" }), {
      status: 404,
      headers: { ...CORS, "content-type": "application/json" },
    });
  },
};
