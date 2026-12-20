package main

import (
	"bytes"
	"errors"
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

func countPUSI(ts []byte, pid uint16) int {
	n := 0
	for off := 0; off+188 <= len(ts); off += 188 {
		p := ts[off : off+188]
		if p[0] != 0x47 {
			continue
		}
		if uint16(p[1]&0x1f)<<8|uint16(p[2]) == pid && p[1]&0x40 != 0 {
			n++
		}
	}
	return n
}

// Streaming remux must produce a complete TS (same PES counts as
// the buffered path) for a faststart source.
func TestStreamRemuxFaststart(t *testing.T) {
	path := os.Getenv("OA_YT_TEST_MP4")
	if path == "" {
		t.Skip("OA_YT_TEST_MP4 not set")
	}
	f, err := os.Open(path)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	var streamed bytes.Buffer
	if err := streamRemuxMP4ToTS(f, &streamed); err != nil {
		t.Fatalf("stream remux: %v", err)
	}
	if streamed.Len() == 0 || streamed.Len()%188 != 0 {
		t.Fatalf("streamed size %d not TS-aligned", streamed.Len())
	}
	if got := countPUSI(streamed.Bytes(), 0x101); got == 0 {
		t.Fatalf("no video PES in streamed output")
	}
	if got := countPUSI(streamed.Bytes(), 0x102); got < 100 {
		t.Fatalf("audio PES count %d, want batched (~1/10 frames)", got)
	}
}

// A moov-at-end MP4 must fail with errNotFaststart and write
// nothing (the caller falls back before committing headers).
func TestStreamRemuxNotFaststart(t *testing.T) {
	path := os.Getenv("OA_YT_TEST_MP4")
	if path == "" {
		t.Skip("OA_YT_TEST_MP4 not set")
	}
	ff, err := exec.LookPath("ffmpeg")
	if err != nil {
		t.Skip("ffmpeg not available")
	}
	out := filepath.Join(t.TempDir(), "slowstart.mp4")
	cmd := exec.Command(ff, "-y", "-v", "error", "-i", path, "-c", "copy", "-movflags", "-faststart", out)
	if err := cmd.Run(); err != nil {
		t.Skipf("ffmpeg remux failed: %v", err)
	}
	f, err := os.Open(out)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	var streamed bytes.Buffer
	err = streamRemuxMP4ToTS(f, &streamed)
	if !errors.Is(err, errNotFaststart) {
		t.Fatalf("want errNotFaststart, got %v", err)
	}
	if streamed.Len() != 0 {
		t.Fatalf("wrote %d bytes before failing", streamed.Len())
	}
}
