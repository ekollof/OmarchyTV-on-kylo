// oa-yt: prototype YouTube resolver for the TV (no Python on the set).
//
//	oa-yt list [uploadsPlaylistID]   # TSV: id<TAB>title (default @dhh37 uploads)
//	oa-yt url <videoID> [maxBytes]   # pick best muxed MP4 (22, then 18),
//	                                 # fetch head bytes, report format + ftyp check
//
// Built static for ARMv7 (GOARM=7 CGO_ENABLED=0): Go's TLS stack is
// self-contained, so it can reach YouTube from the TV where busybox
// wget cannot. Extraction via github.com/kkdai/youtube/v2 (InnerTube
// + decipher in pure Go). Playback (MP4->TS remux) is phase 2 and
// deliberately not in this prototype.
package main

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net"
	"net/http"
	"os"
	"strconv"
	"time"

	"github.com/kkdai/youtube/v2"
)

// youtubeClient returns a client whose DNS goes over HTTPS to a
// public resolver by IP literal: the TV router's DNS answers break
// glibc/busybox (and Go's default, and plain-UDP public DNS) for
// www.youtube.com (0.0.0.0), verified on-set 2026-12-20. DoH to
// 1.1.1.1 bypasses UDP/53 entirely.
func dohLookup(client *http.Client, host string) ([]string, error) {
	if ip := net.ParseIP(host); ip != nil {
		return []string{host}, nil
	}
	req, err := http.NewRequestWithContext(context.Background(), "GET",
		"https://1.1.1.1/dns-query?name="+host+"&type=A", nil)
	if err != nil {
		return nil, err
	}
	req.Header.Set("Accept", "application/dns-json")
	resp, err := client.Do(req)
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	var out struct {
		Answer []struct {
			Data string `json:"data"`
		} `json:"Answer"`
	}
	if err := json.NewDecoder(resp.Body).Decode(&out); err != nil {
		return nil, err
	}
	var ips []string
	for _, a := range out.Answer {
		if net.ParseIP(a.Data) != nil {
			ips = append(ips, a.Data)
		}
	}
	if len(ips) == 0 {
		return nil, fmt.Errorf("no A records for %s", host)
	}
	return ips, nil
}

func youtubeClient(playerParams string) youtube.Client {
	doh := &http.Client{Transport: &http.Transport{
		Proxy:                 nil,
		DialContext:           (&net.Dialer{}).DialContext,
		TLSHandshakeTimeout:   10 * time.Second,
		ResponseHeaderTimeout: 10 * time.Second,
	}}
	dial := func(ctx context.Context, network, address string) (net.Conn, error) {
		host, port, err := net.SplitHostPort(address)
		if err != nil {
			return nil, err
		}
		ips, err := dohLookup(doh, host)
		if err != nil {
			return nil, err
		}
		var d net.Dialer
		var lastErr error
		for _, ip := range ips {
			conn, err := d.DialContext(ctx, network, net.JoinHostPort(ip, port))
			if err == nil {
				return conn, nil
			}
			lastErr = err
		}
		return nil, lastErr
	}
	tr := &http.Transport{
		Proxy:                 nil,
		DialContext:           dial,
		TLSHandshakeTimeout:   10 * time.Second,
		ResponseHeaderTimeout: 30 * time.Second,
	}
	return youtube.Client{
		HTTPClient:   &http.Client{Transport: tr},
		PlayerParams: playerParams,
	}
}

const dhhUploads = "UUUkM9uMpWatT7gVWShgtKFw" // UCUkM9uMpWatT7gVWShgtKFw with UU prefix

func fatal(format string, args ...any) {
	fmt.Fprintf(os.Stderr, "oa-yt: "+format+"\n", args...)
	os.Exit(1)
}

func cmdList(args []string) {
	id := dhhUploads
	if len(args) > 0 {
		id = args[0]
	}
	client := youtubeClient("")
	pl, err := client.GetPlaylist(id)
	if err != nil {
		fatal("playlist: %v", err)
	}
	for _, v := range pl.Videos {
		fmt.Printf("%s\t%s\n", v.ID, v.Title)
	}
}

// pickMuxed chooses a playable progressive format: prefer itag 22
// (720p) then 18 (360p), else the tallest <=720p with a video track.
func pickMuxed(video *youtube.Video) (youtube.Format, bool) {
	var cands []youtube.Format
	for _, f := range video.Formats.WithAudioChannels() {
		if f.Width > 0 {
			cands = append(cands, f)
		}
	}
	if len(cands) == 0 {
		return youtube.Format{}, false
	}
	for _, want := range []int{22, 18} {
		for _, f := range cands {
			if f.ItagNo == want {
				return f, true
			}
		}
	}
	pick := cands[0]
	for _, f := range cands {
		if f.Height <= 720 && f.Height > pick.Height {
			pick = f
		}
	}
	return pick, true
}

func cmdURL(args []string) {
	if len(args) < 1 {
		fatal("usage: oa-yt url <videoID> [maxBytes]")
	}
	maxBytes := int64(65536)
	if len(args) > 1 {
		if n, err := strconv.ParseInt(args[1], 10, 64); err == nil && n > 0 {
			maxBytes = n
		}
	}
	client := youtubeClient("2AMB")
	video, err := client.GetVideo(args[0])
	if err != nil {
		fatal("getvideo: %v", err)
	}
	pick, ok := pickMuxed(video)
	if !ok {
		fatal("no muxed video formats")
	}
	stream, _, err := client.GetStream(video, &pick)
	if err != nil {
		fatal("getstream: %v", err)
	}
	defer stream.Close()
	head, err := io.ReadAll(io.LimitReader(stream, maxBytes))
	if err != nil {
		fatal("read: %v", err)
	}
	ftyp := len(head) >= 8 && string(head[4:8]) == "ftyp"
	fmt.Printf("itag=%d %dx%d bytes=%d ftyp=%v\n", pick.ItagNo,
		pick.Width, pick.Height, len(head), ftyp)
}

func main() {
	if len(os.Args) < 2 {
		fatal("usage: oa-yt list [playlistID] | url <videoID> [maxBytes] | serve [addr] | remux <in.mp4> <out.ts>")
	}
	switch os.Args[1] {
	case "list":
		cmdList(os.Args[2:])
	case "url":
		cmdURL(os.Args[2:])
	case "serve":
		cmdServe(os.Args[2:])
	case "remux":
		cmdRemux(os.Args[2:])
	default:
		fatal("unknown command %q", os.Args[1])
	}
}
