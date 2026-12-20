// oa-yt serve: localhost resolver+remux server for the TV itself.
//
//	GET /list          TSV id<TAB>title for @dhh37 (cached 10 min)
//	GET /play?id=<vid> MPEG-TS stream: download the muxed MP4
//	                   (itag 22/18), remux to TS in pure Go, cache
//	                   the TS file under the cache dir, serve it.
//
// The TV-side dhh widget/Cinemarchy point DH_BASE at
// http://127.0.0.1:8780 so playback needs no other host. Storage
// ceiling: formats above ~16 MB are rejected (the set's /buffer
// has ~20 MB free after the binary itself); the download is held
// in memory and remuxed straight to the cache file so peak disk
// use is one TS. Long/720p videos need the streaming-remux
// follow-up recorded in TODO.
package main

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"time"

	"github.com/kkdai/youtube/v2"
)

var ytIDRe = regexp.MustCompile(`^[A-Za-z0-9_-]{6,20}$`)

// TV /buffer budget: ~16 MB binary + <=16 MB TS cache fits the
// ~36 MB free; the MP4 is held in RAM (16 MB cap) and the TS is
// written after evicting older entries, so peak disk stays ~20 MB.
const ytMaxDownload = 16_000_000
const ytMaxCache = 16_000_000

type ytServer struct {
	client   youtube.Client
	cacheDir string
	mu       sync.Mutex
	listBody []byte
	listAt   time.Time
}

func (s *ytServer) list() ([]byte, error) {
	s.mu.Lock()
	if s.listBody != nil && time.Since(s.listAt) < 10*time.Minute {
		body := s.listBody
		s.mu.Unlock()
		return body, nil
	}
	s.mu.Unlock()
	pl, err := s.client.GetPlaylist(dhhUploads)
	if err != nil {
		return nil, err
	}
	var b strings.Builder
	for _, v := range pl.Videos {
		if ytIDRe.MatchString(v.ID) {
			title := strings.NewReplacer("\t", " ", "\n", " ").Replace(v.Title)
			fmt.Fprintf(&b, "%s\t%s\n", v.ID, title)
		}
	}
	body := []byte(b.String())
	s.mu.Lock()
	s.listBody = body
	s.listAt = time.Now()
	s.mu.Unlock()
	return body, nil
}

// errTooLarge marks the download-cap failures that may still
// succeed via streaming remux (faststart sources only).
var errTooLarge = fmt.Errorf("format too large for set cache")

func (s *ytServer) prepareTS(id string) (string, error) {
	ts := filepath.Join(s.cacheDir, id+".ts")
	if st, err := os.Stat(ts); err == nil && st.Size() > 0 {
		return ts, nil
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if st, err := os.Stat(ts); err == nil && st.Size() > 0 {
		return ts, nil
	}
	video, err := s.client.GetVideo(id)
	if err != nil {
		return "", err
	}
	pick, ok := pickMuxed(video)
	if !ok {
		return "", fmt.Errorf("no muxed format")
	}
	if pick.ContentLength > ytMaxDownload {
		return "", fmt.Errorf("%w (%d bytes)", errTooLarge, pick.ContentLength)
	}
	stream, _, err := s.client.GetStream(video, &pick)
	if err != nil {
		return "", err
	}
	defer stream.Close()
	// Hold the MP4 in memory (no temp file on the tight /buffer)
	// and remux straight to the cache file.
	mp4, err := io.ReadAll(io.LimitReader(stream, ytMaxDownload+1))
	if err != nil {
		return "", err
	}
	if int64(len(mp4)) > ytMaxDownload {
		return "", fmt.Errorf("%w (download exceeds %d bytes)", errTooLarge, ytMaxDownload)
	}
	// Make room first: peak disk = old cache + incoming TS.
	s.pruneCacheLocked(ts, ytMaxCache-int64(len(mp4)))
	tmpTS := ts + ".tmp"
	f, err := os.Create(tmpTS)
	if err != nil {
		return "", err
	}
	remuxErr := remuxMP4ToTS(bytes.NewReader(mp4), f)
	closeErr := f.Close()
	if remuxErr != nil {
		os.Remove(tmpTS)
		return "", remuxErr
	}
	if closeErr != nil {
		os.Remove(tmpTS)
		return "", closeErr
	}
	if err := os.Rename(tmpTS, ts); err != nil {
		return "", err
	}
	s.pruneCacheLocked(ts, ytMaxCache)
	return ts, nil
}

// pruneCacheLocked evicts oldest .ts files (never `keep`) until
// the cache total fits budget. Caller holds s.mu (prepareTS path).
func (s *ytServer) pruneCacheLocked(keep string, budget int64) {
	if budget < 0 {
		budget = 0
	}
	entries, _ := filepath.Glob(filepath.Join(s.cacheDir, "*.ts"))
	type ent struct {
		path string
		size int64
		mt   time.Time
	}
	var all []ent
	var total int64
	for _, p := range entries {
		if st, err := os.Stat(p); err == nil {
			all = append(all, ent{p, st.Size(), st.ModTime()})
			total += st.Size()
		}
	}
	for total > budget && len(all) > 0 {
		old := -1
		for i := range all {
			if all[i].path == keep {
				continue // never evict the file being written/just written
			}
			if old < 0 || all[i].mt.Before(all[old].mt) {
				old = i
			}
		}
		if old < 0 {
			break
		}
		total -= all[old].size
		os.Remove(all[old].path)
		all = append(all[:old], all[old+1:]...)
	}
}

func (s *ytServer) streamMP4(w http.ResponseWriter, r *http.Request, id string) error {
	video, err := s.client.GetVideo(id)
	if err != nil {
		return err
	}
	pick, ok := pickMuxed(video)
	if !ok {
		return fmt.Errorf("no muxed format")
	}
	stream, _, err := s.client.GetStream(video, &pick)
	if err != nil {
		return err
	}
	defer stream.Close()
	// Buffer (<= cap) so ServeContent can answer Range requests:
	// progressive MP4 demuxers probe the tail for the moov atom.
	mp4, err := io.ReadAll(io.LimitReader(stream, ytMaxDownload+1))
	if err != nil {
		return err
	}
	if int64(len(mp4)) > ytMaxDownload {
		return fmt.Errorf("download exceeds %d bytes", ytMaxDownload)
	}
	http.ServeContent(w, r, "video.mp4", time.Time{}, bytes.NewReader(mp4))
	return nil
}

// streamPlay remuxes without caching: faststart sources stream
// with O(window) memory at any size; errNotFaststart fails
// before any byte is written so the caller can still 502.
func (s *ytServer) streamPlay(w http.ResponseWriter, id string) error {
	video, err := s.client.GetVideo(id)
	if err != nil {
		return err
	}
	pick, ok := pickMuxed(video)
	if !ok {
		return fmt.Errorf("no muxed format")
	}
	stream, _, err := s.client.GetStream(video, &pick)
	if err != nil {
		return err
	}
	defer stream.Close()
	w.Header().Set("Content-Type", "video/mp2t")
	return streamRemuxMP4ToTS(stream, w)
}

func ytPlayerPage(id string) string {
	// Diagnostic banner: the fixed-position state line separates
	// "page renders" from "media plays" when debugging on-device.
	return "<!DOCTYPE html><html><head><meta charset=utf-8>" +
		"<style>html,body{margin:0;padding:0;background:#000;height:100%}" +
		"video{width:100%;height:100%;background:#000}" +
		"#s{position:fixed;top:0;left:0;color:#0f0;font:28px monospace;background:#000}</style></head><body>" +
		"<video id=v autoplay muted playsinline src=\"/play.mp4?id=" + id + "\"></video>" +
		"<div id=s>init</div>" +
		"<script>var v=document.getElementById('v'),s=document.getElementById('s');" +
		"function upd(t){s.textContent=t+' rs='+v.readyState+' ns='+v.networkState+' paused='+v.paused+' t='+v.currentTime.toFixed(1);}" +
		"v.addEventListener('playing',function(){v.muted=false;upd('PLAYING');});" +
		"v.addEventListener('pause',function(){upd('PAUSED');});" +
		"v.addEventListener('error',function(){upd('ERROR '+(v.error?v.error.code+' '+v.error.message:''));});" +
		"v.addEventListener('canplay',function(){upd('CANPLAY');});" +
		"setInterval(function(){upd('tick');},1000);" +
		"v.play().catch(function(e){upd('play() rejected '+e.name);});</script>" +
		"</body></html>"
}

func (s *ytServer) handle(w http.ResponseWriter, r *http.Request) {
	switch r.URL.Path {
	case "/health":
		io.WriteString(w, "ok\n")
	case "/list":
		body, err := s.list()
		if err != nil {
			http.Error(w, "list failed: "+err.Error(), http.StatusBadGateway)
			return
		}
		w.Header().Set("Content-Type", "text/plain; charset=utf-8")
		w.Write(body)
	case "/play":
		id := r.URL.Query().Get("id")
		if !ytIDRe.MatchString(id) {
			http.Error(w, "bad id", http.StatusBadRequest)
			return
		}
		ts, err := s.prepareTS(id)
		if err != nil && errors.Is(err, errTooLarge) {
			// Over the cache cap: stream-remux without caching
			// (faststart only; fails clean before any output).
			if serr := s.streamPlay(w, id); serr == nil {
				return
			} else {
				err = serr
			}
		}
		if err != nil {
			http.Error(w, "play failed: "+err.Error(), http.StatusBadGateway)
			return
		}
		http.ServeFile(w, r, ts)
	case "/play.mp4":
		// Raw muxed MP4 streamed straight through (no disk cache):
		// the Cobalt player's progressive demuxer takes it directly,
		// no TS remux needed.
		id := r.URL.Query().Get("id")
		if !ytIDRe.MatchString(id) {
			http.Error(w, "bad id", http.StatusBadRequest)
			return
		}
		if err := s.streamMP4(w, r, id); err != nil {
			http.Error(w, "play.mp4 failed: "+err.Error(), http.StatusBadGateway)
			return
		}
	case "/v.html":
		// Minimal fullscreen player page for Cobalt (--url=.../v.html?id=).
		id := r.URL.Query().Get("id")
		if !ytIDRe.MatchString(id) {
			http.Error(w, "bad id", http.StatusBadRequest)
			return
		}
		w.Header().Set("Content-Type", "text/html; charset=utf-8")
		io.WriteString(w, ytPlayerPage(id))
	default:
		http.NotFound(w, r)
	}
}

func cmdServe(args []string) {
	addr := "127.0.0.1:8780"
	if len(args) > 0 {
		addr = args[0]
	}
	cacheDir := os.Getenv("OA_YT_CACHE")
	if cacheDir == "" {
		cacheDir = "/buffer/openaurora/yt-cache"
	}
	if err := os.MkdirAll(cacheDir, 0755); err != nil {
		fatal("cache dir: %v", err)
	}
	s := &ytServer{client: youtubeClient("2AMB"), cacheDir: cacheDir}
	fmt.Fprintf(os.Stderr, "oa-yt serve on %s cache=%s\n", addr, cacheDir)
	if err := http.ListenAndServe(addr, http.HandlerFunc(s.handle)); err != nil {
		fatal("serve: %v", err)
	}
}

func cmdRemux(args []string) {
	if len(args) < 2 {
		fatal("usage: oa-yt remux <in.mp4> <out.ts>")
	}
	if err := remuxFile(args[0], args[1]); err != nil {
		fatal("remux: %v", err)
	}
}
