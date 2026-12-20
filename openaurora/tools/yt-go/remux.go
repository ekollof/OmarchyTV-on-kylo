// Pure-Go MP4 (progressive, avc1+mp4a) -> MPEG-TS remuxer for oa-yt.
//
// The TV has no ffmpeg and its vendor GStreamer stack lacks an MP4
// demuxer, so the on-set resolver transmuxes itself: parse moov
// sample tables, interleave by DTS, convert AVC length-prefixed
// NALs to Annex B (injecting SPS/PPS from avcC at keyframes),
// wrap AAC frames in ADTS, and emit PAT/PMT/PES/TS packets.
// Stream-copy only; timestamps convert track timescale -> 90 kHz.
package main

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"io"
	"os"
	"sort"
)

type mp4Box struct {
	typ  string
	body []byte // box payload (after header)
}

func parseBoxes(data []byte) ([]mp4Box, error) {
	var boxes []mp4Box
	for len(data) >= 8 {
		size := int(binary.BigEndian.Uint32(data[:4]))
		typ := string(data[4:8])
		hdr := 8
		if size == 1 {
			if len(data) < 16 {
				return nil, fmt.Errorf("truncated largesize box %s", typ)
			}
			size = int(binary.BigEndian.Uint64(data[8:16]))
			hdr = 16
		} else if size == 0 {
			size = len(data)
		}
		if size < hdr || size > len(data) {
			return nil, fmt.Errorf("box %s size %d out of range", typ, size)
		}
		boxes = append(boxes, mp4Box{typ, data[hdr:size]})
		data = data[size:]
	}
	return boxes, nil
}

func findBox(boxes []mp4Box, typ string) *mp4Box {
	for i := range boxes {
		if boxes[i].typ == typ {
			return &boxes[i]
		}
	}
	return nil
}

type sample struct {
	offset int64
	size   int
	dts    int64 // track timescale units
	cts    int64 // track timescale units
	key    bool
}

type track struct {
	isVideo   bool
	timescale int64
	samples   []sample
	sps       [][]byte
	pps       [][]byte
	asc       [2]byte // AudioSpecificConfig (audio only)
}

func u32(b []byte) uint32 { return binary.BigEndian.Uint32(b) }
func u16(b []byte) uint16 { return binary.BigEndian.Uint16(b) }

func parseTrack(trak []byte) (*track, error) {
	boxes, err := parseBoxes(trak)
	if err != nil {
		return nil, err
	}
	tr := &track{}
	mdia := findBox(boxes, "mdia")
	if mdia == nil {
		return nil, fmt.Errorf("no mdia")
	}
	mdiaBoxes, err := parseBoxes(mdia.body)
	if err != nil {
		return nil, err
	}
	if mdhd := findBox(mdiaBoxes, "mdhd"); mdhd != nil && len(mdhd.body) >= 20 {
		version := mdhd.body[0]
		if version == 1 {
			tr.timescale = int64(u32(mdhd.body[20:24]))
		} else {
			tr.timescale = int64(u32(mdhd.body[12:16]))
		}
	}
	if tr.timescale == 0 {
		tr.timescale = 90000
	}
	hdlr := findBox(mdiaBoxes, "hdlr")
	if hdlr != nil && len(hdlr.body) >= 12 {
		tr.isVideo = string(hdlr.body[8:12]) == "vide"
	}
	minf := findBox(mdiaBoxes, "minf")
	if minf == nil {
		return nil, fmt.Errorf("no minf")
	}
	minfBoxes, err := parseBoxes(minf.body)
	if err != nil {
		return nil, err
	}
	stbl := findBox(minfBoxes, "stbl")
	if stbl == nil {
		return nil, fmt.Errorf("no stbl")
	}
	sb, err := parseBoxes(stbl.body)
	if err != nil {
		return nil, err
	}

	// Codec config from stsd first entry.
	if stsd := findBox(sb, "stsd"); stsd != nil && len(stsd.body) >= 16 {
		entry := stsd.body[8:]
		inner, err := parseBoxes(entry)
		if err == nil && len(inner) > 0 {
			// Child boxes start after the sample-entry fixed fields:
			// 78 bytes (visual) / 28 bytes (audio, version 0).
			childOff := 28
			if tr.isVideo {
				childOff = 78
			}
			var childBoxes []mp4Box
			if len(inner[0].body) > childOff {
				childBoxes, _ = parseBoxes(inner[0].body[childOff:])
			}
			if avcC := findBox(childBoxes, "avcC"); avcC != nil && len(avcC.body) >= 7 {
				b := avcC.body
				numSPS := int(b[5] & 0x1f)
				p := 6
				for i := 0; i < numSPS && p+2 <= len(b); i++ {
					n := int(u16(b[p:]))
					p += 2
					if p+n <= len(b) {
						tr.sps = append(tr.sps, b[p:p+n])
					}
					p += n
				}
				if p < len(b) {
					numPPS := int(b[p])
					p++
					for i := 0; i < numPPS && p+2 <= len(b); i++ {
						n := int(u16(b[p:]))
						p += 2
						if p+n <= len(b) {
							tr.pps = append(tr.pps, b[p:p+n])
						}
						p += n
					}
				}
			}
			if esds := findBox(childBoxes, "esds"); esds != nil {
				// Descriptor walk: find tag 0x05 (decoderSpecificInfo).
				eb := esds.body
				for i := 0; i+2 < len(eb); i++ {
					if eb[i] == 0x05 && i+3 < len(eb) {
						ln := int(eb[i+1])
						if ln >= 2 && i+2+ln <= len(eb) {
							copy(tr.asc[:], eb[i+2:i+4])
							break
						}
					}
				}
			}
		}
	}

	// Sample sizes.
	var sizes []int
	if stsz := findBox(sb, "stsz"); stsz != nil && len(stsz.body) >= 12 {
		sampleSize := u32(stsz.body[4:8])
		count := int(u32(stsz.body[8:12]))
		if sampleSize != 0 {
			for i := 0; i < count; i++ {
				sizes = append(sizes, int(sampleSize))
			}
		} else {
			for i := 0; i < count && 12+i*4+4 <= len(stsz.body); i++ {
				sizes = append(sizes, int(u32(stsz.body[12+i*4:])))
			}
		}
	}
	if len(sizes) == 0 {
		return nil, fmt.Errorf("no stsz")
	}

	// Decode deltas.
	deltas := make([]int64, 0, len(sizes))
	if stts := findBox(sb, "stts"); stts != nil && len(stts.body) >= 8 {
		count := int(u32(stts.body[4:8]))
		p := 8
		for e := 0; e < count && p+8 <= len(stts.body); e++ {
			run := int(u32(stts.body[p:]))
			delta := int64(u32(stts.body[p+4:]))
			if stts.body[0] == 1 && p+12 <= len(stts.body) {
				delta = int64(binary.BigEndian.Uint64(stts.body[p+4 : p+12]))
				p += 12
			} else {
				p += 8
			}
			for i := 0; i < run; i++ {
				deltas = append(deltas, delta)
			}
		}
	}
	for len(deltas) < len(sizes) {
		deltas = append(deltas, 0)
	}

	// Composition offsets.
	offsets := make([]int64, len(sizes))
	if ctts := findBox(sb, "ctts"); ctts != nil && len(ctts.body) >= 8 {
		count := int(u32(ctts.body[4:8]))
		p := 8
		idx := 0
		for e := 0; e < count && p+8 <= len(ctts.body); e++ {
			run := int(u32(ctts.body[p:]))
			var off int64
			if ctts.body[0] == 1 {
				off = int64(int32(u32(ctts.body[p+4:])))
			} else {
				off = int64(u32(ctts.body[p+4:]))
			}
			p += 8
			for i := 0; i < run && idx < len(offsets); i++ {
				offsets[idx] = off
				idx++
			}
		}
	}

	// Keyframes.
	key := make(map[int]bool)
	if stss := findBox(sb, "stss"); stss != nil && len(stss.body) >= 8 {
		count := int(u32(stss.body[4:8]))
		for i := 0; i < count && 8+i*4+4 <= len(stss.body); i++ {
			key[int(u32(stss.body[8+i*4:]))-1] = true
		}
	} else {
		key[0] = true
	}

	// Chunk offsets.
	var chunkOffsets []int64
	if stco := findBox(sb, "stco"); stco != nil && len(stco.body) >= 8 {
		count := int(u32(stco.body[4:8]))
		for i := 0; i < count && 8+i*4+4 <= len(stco.body); i++ {
			chunkOffsets = append(chunkOffsets, int64(u32(stco.body[8+i*4:])))
		}
	} else if co64 := findBox(sb, "co64"); co64 != nil && len(co64.body) >= 8 {
		count := int(u32(co64.body[4:8]))
		for i := 0; i < count && 8+i*8+8 <= len(co64.body); i++ {
			chunkOffsets = append(chunkOffsets, int64(binary.BigEndian.Uint64(co64.body[8+i*8:])))
		}
	}
	if len(chunkOffsets) == 0 {
		return nil, fmt.Errorf("no chunk offsets")
	}

	// Samples-per-chunk runs.
	type scRun struct{ first, perChunk int }
	var runs []scRun
	if stsc := findBox(sb, "stsc"); stsc != nil && len(stsc.body) >= 8 {
		count := int(u32(stsc.body[4:8]))
		for i := 0; i < count && 8+i*12+12 <= len(stsc.body); i++ {
			p := 8 + i*12
			runs = append(runs, scRun{int(u32(stsc.body[p:])), int(u32(stsc.body[p+4:]))})
		}
	}
	if len(runs) == 0 {
		runs = []scRun{{1, 1}}
	}

	// Walk chunks assembling samples.
	si := 0
	dts := int64(0)
	for ci, coff := range chunkOffsets {
		if si >= len(sizes) {
			break
		}
		per := runs[len(runs)-1].perChunk
		for _, rn := range runs {
			if ci+1 >= rn.first {
				per = rn.perChunk
			}
		}
		off := coff
		for k := 0; k < per && si < len(sizes); k++ {
			tr.samples = append(tr.samples, sample{
				offset: off,
				size:   sizes[si],
				dts:    dts,
				cts:    dts + offsets[si],
				key:    key[si],
			})
			off += int64(sizes[si])
			dts += deltas[si]
			si++
		}
	}
	return tr, nil
}

func to90(v int64, timescale int64) int64 {
	if timescale == 90000 {
		return v
	}
	return (v*90000 + timescale/2) / timescale
}

func crc32mpeg(b []byte) uint32 {
	crc := uint32(0xFFFFFFFF)
	for _, c := range b {
		crc ^= uint32(c) << 24
		for i := 0; i < 8; i++ {
			if crc&0x80000000 != 0 {
				crc = (crc << 1) ^ 0x04C11DB7
			} else {
				crc <<= 1
			}
		}
	}
	return crc
}

type tsMux struct {
	w     io.Writer
	cc    map[uint16]int
	patAt int // packet counter for PAT/PMT insertion
}

func (m *tsMux) packet(pid uint16, pusi bool, payload []byte, pcr int64, hasPCR bool) error {
	// Split payload into <=184-byte TS packets with stuffing PCRs.
	first := true
	for {
		avail := 184
		if hasPCR && first {
			avail = 176 // PCM: adaptation field carries PCR (+7 bytes incl. stuffing header)
		}
		chunk := payload
		isLast := false
		if len(chunk) <= avail {
			isLast = true
		} else {
			chunk = payload[:avail]
		}
		var hdr [4]byte
		hdr[0] = 0x47
		b1 := byte(pid >> 8)
		if pusi && first {
			b1 |= 0x40
		}
		hdr[1] = b1
		hdr[2] = byte(pid)
		cc := m.cc[pid]
		m.cc[pid] = (cc + 1) & 0xF
		// Adaptation field length: stuffing + optional PCR.
		stuff := 188 - 4 - len(chunk)
		var afLen int
		mode := byte(1) // payload only
		if hasPCR && first {
			mode = 3 // adaptation + payload
			afLen = stuff - 1
			if afLen < 7 {
				afLen = 7
			}
		} else if stuff > 0 {
			mode = 3 // adaptation field + payload (stuffing)
			afLen = stuff - 1
		}
		hdr[3] = mode<<4 | byte(cc)
		var pkt bytes.Buffer
		pkt.Write(hdr[:])
		if mode != 1 {
			pkt.WriteByte(byte(afLen))
			filled := 1 // length byte itself
			if afLen >= 1 {
				flags := byte(0)
				if hasPCR && first {
					flags |= 0x10
				}
				pkt.WriteByte(flags)
				filled++
			}
			if hasPCR && first && afLen >= 7 {
				p := uint64(pcr)
				var pcrb [6]byte
				pcrb[0] = byte(p >> 25)
				pcrb[1] = byte(p >> 17)
				pcrb[2] = byte(p >> 9)
				pcrb[3] = byte(p >> 1)
				pcrb[4] = byte(p&1)<<7 | 0x7E // base LSB + reserved; ext=0
				pcrb[5] = 0
				pkt.Write(pcrb[:])
				filled += 6
			}
			// Fill remaining adaptation bytes with 0xFF.
			for filled <= afLen {
				pkt.WriteByte(0xFF)
				filled++
			}
		}
		pkt.Write(chunk)
		// Pad to 188 if adaptation math left a gap (should not happen).
		for pkt.Len() < 188 {
			pkt.WriteByte(0xFF)
		}
		if _, err := m.w.Write(pkt.Bytes()[:188]); err != nil {
			return err
		}
		if isLast {
			return nil
		}
		payload = payload[len(chunk):]
		first = false
	}
}

func boolToInt(b bool) int {
	if b {
		return 1
	}
	return 0
}

func (m *tsMux) patPMT() error {
	// PAT: program 1 -> PMT pid 0x100. Payload: pointer_field(0)
	// then the section (table_id 0, section_length 13).
	var pat bytes.Buffer
	pat.WriteByte(0x00) // pointer_field
	secStart := pat.Len()
	pat.Write([]byte{0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00})
	pat.Write([]byte{0x00, 0x01, 0xE1, 0x00})
	crc := crc32mpeg(pat.Bytes()[secStart:])
	var cb [4]byte
	binary.BigEndian.PutUint32(cb[:], crc)
	pat.Write(cb[:])
	if err := m.packet(0x0000, true, pat.Bytes(), 0, false); err != nil {
		return err
	}
	// PMT: PCR pid 0x101; streams 0x1B@0x101 (H264), 0x0F@0x102 (AAC ADTS).
	// Payload: pointer_field(0) then the section (table_id 2).
	var pmt bytes.Buffer
	pmt.WriteByte(0x00) // pointer_field
	secStart = pmt.Len()
	pmt.Write([]byte{0x02, 0xB0, 0x17, 0x00, 0x01, 0xC1, 0x00, 0x00})
	pmt.Write([]byte{0xE1, 0x01})       // PCR pid 0x101
	pmt.Write([]byte{0xF0, 0x00})       // program info length 0
	pmt.Write([]byte{0x1B, 0xE1, 0x01, 0xF0, 0x00}) // H264
	pmt.Write([]byte{0x0F, 0xE1, 0x02, 0xF0, 0x00}) // AAC ADTS
	crc = crc32mpeg(pmt.Bytes()[secStart:])
	binary.BigEndian.PutUint32(cb[:], crc)
	pmt.Write(cb[:])
	return m.packet(0x0100, true, pmt.Bytes(), 0, false)
}

func pesHeader(streamID byte, pts, dts int64, hasDTS bool, payloadLen int) []byte {
	var b bytes.Buffer
	b.Write([]byte{0x00, 0x00, 0x01, streamID})
	// PES packet length: 0 for video (unbounded), exact for audio.
	pesLen := 0
	if streamID != 0xE0 {
		pesLen = 3 + 5 + boolToInt(hasDTS)*5 + payloadLen
		if hasDTS {
			pesLen = 3 + 10 + payloadLen
		}
	}
	var tmp [2]byte
	binary.BigEndian.PutUint16(tmp[:], uint16(pesLen))
	b.Write(tmp[:])
	flags := byte(0x80)
	hdrLen := byte(5)
	if hasDTS {
		flags = 0xC0
		hdrLen = 10
	}
	b.Write([]byte{0x80, flags, hdrLen})
	enc := func(prefix byte, v int64) {
		u := uint64(v)
		b.WriteByte(prefix | byte((u>>30)&7)<<1 | 1)
		b.WriteByte(byte(u >> 22))
		b.WriteByte(byte((u>>15)&0x7F)<<1 | 1)
		b.WriteByte(byte(u >> 7))
		b.WriteByte(byte(u&0x7F)<<1 | 1)
	}
	if hasDTS {
		enc(0x30, pts)
		enc(0x10, dts)
	} else {
		enc(0x20, pts)
	}
	return b.Bytes()
}

// annexB converts one AVC sample to Annex B, injecting AUD per
// access unit and SPS/PPS at keyframes. The AUD and the 1.4 s
// timestamp base below mirror ffmpeg's mpegtsenc output, which
// the vendor MFC pipeline (oa-introplay) was proven against:
// without AUD it submits only ~half the frames.
func annexB(tr *track, s sample, payload []byte) []byte {
	var out bytes.Buffer
	out.Write([]byte{0, 0, 0, 1, 0x09, 0xF0}) // AUD, primary_pic_type=0
	if s.key {
		for _, sps := range tr.sps {
			out.Write([]byte{0, 0, 0, 1})
			out.Write(sps)
		}
		for _, pps := range tr.pps {
			out.Write([]byte{0, 0, 0, 1})
			out.Write(pps)
		}
	}
	for len(payload) >= 4 {
		n := int(binary.BigEndian.Uint32(payload[:4]))
		payload = payload[4:]
		if n > len(payload) {
			n = len(payload)
		}
		out.Write([]byte{0, 0, 0, 1})
		out.Write(payload[:n])
		payload = payload[n:]
	}
	return out.Bytes()
}

func adtsFrame(tr *track, payload []byte) []byte {
	profile := int(tr.asc[0]>>3) - 1
	if profile < 0 {
		profile = 1
	}
	srIdx := int(tr.asc[0]&0x07)<<1 | int(tr.asc[1]>>7)
	ch := int(tr.asc[1]>>3) & 0x07
	if ch == 0 {
		ch = 2
	}
	frameLen := 7 + len(payload)
	hdr := []byte{
		0xFF, 0xF1,
		byte(profile<<6 | srIdx<<2 | (ch >> 2)),
		byte((ch&0x03)<<6 | frameLen>>11),
		byte(frameLen >> 3),
		byte((frameLen&0x07)<<5 | 0x1F),
		0xFC,
	}
	return append(hdr, payload...)
}

type timedSample struct {
	tr    *track
	s     sample
	dts90 int64
	cts90 int64
}

func parseMoovTracks(moovBody []byte) ([]*track, error) {
	moovBoxes, err := parseBoxes(moovBody)
	if err != nil {
		return nil, err
	}
	var tracks []*track
	for _, b := range moovBoxes {
		if b.typ != "trak" {
			continue
		}
		tr, err := parseTrack(b.body)
		if err != nil {
			return nil, fmt.Errorf("track: %w", err)
		}
		tracks = append(tracks, tr)
	}
	if len(tracks) == 0 {
		return nil, fmt.Errorf("no tracks")
	}
	return tracks, nil
}

// buildTimed assigns 90 kHz timestamps (1.4 s base, matching
// ffmpeg's mpegtsenc start offset for decoder preroll headroom),
// aligns first audio PTS to first video PTS, sorts by DTS.
func buildTimed(tracks []*track) []timedSample {
	const tsBase = 126000
	var all []timedSample
	for _, tr := range tracks {
		for _, s := range tr.samples {
			all = append(all, timedSample{tr, s,
				tsBase + to90(s.dts, tr.timescale),
				tsBase + to90(s.cts, tr.timescale)})
		}
	}
	sort.SliceStable(all, func(i, j int) bool { return all[i].dts90 < all[j].dts90 })
	var vMin, aMin int64 = -1, -1
	for _, ts := range all {
		if ts.tr.isVideo {
			if vMin < 0 || ts.cts90 < vMin {
				vMin = ts.cts90
			}
		} else if aMin < 0 || ts.cts90 < aMin {
			aMin = ts.cts90
		}
	}
	if vMin >= 0 && aMin >= 0 && vMin > aMin {
		d := vMin - aMin
		for i := range all {
			if !all[i].tr.isVideo {
				all[i].dts90 += d
				all[i].cts90 += d
			}
		}
		sort.SliceStable(all, func(i, j int) bool { return all[i].dts90 < all[j].dts90 })
	}
	return all
}

type tsEmitter struct {
	mux      *tsMux
	lastPCR  int64
	pktCount int
	firstDTS int64
}

func newTSEmitter(out io.Writer, firstDTS int64) (*tsEmitter, error) {
	e := &tsEmitter{mux: &tsMux{w: out, cc: make(map[uint16]int)},
		lastPCR: -1 << 62, firstDTS: firstDTS}
	if err := e.mux.patPMT(); err != nil {
		return nil, err
	}
	return e, nil
}

func (e *tsEmitter) emit(pid uint16, sid byte, payload []byte, pts, dts int64, hasDTS bool) error {
	pes := pesHeader(sid, pts, dts, hasDTS, len(payload))
	pes = append(pes, payload...)
	wantPCR := pid == 0x101 && (dts-e.lastPCR >= 3600 || e.lastPCR < 0 && dts == e.firstDTS)
	if err := e.mux.packet(pid, true, pes, dts, wantPCR); err != nil {
		return err
	}
	if wantPCR {
		e.lastPCR = dts
	}
	e.pktCount++
	if e.pktCount%20 == 0 {
		return e.mux.patPMT()
	}
	return nil
}

func remuxMP4ToTS(in io.Reader, out io.Writer) error {
	data, err := io.ReadAll(in)
	if err != nil {
		return err
	}
	boxes, err := parseBoxes(data)
	if err != nil {
		return err
	}
	moov := findBox(boxes, "moov")
	if moov == nil {
		return fmt.Errorf("no moov")
	}
	tracks, err := parseMoovTracks(moov.body)
	if err != nil {
		return err
	}
	all := buildTimed(tracks)
	if len(all) == 0 {
		return fmt.Errorf("no samples")
	}
	em, err := newTSEmitter(out, all[0].dts90)
	if err != nil {
		return err
	}
	// Batch ~10 AAC frames per audio PES (ffmpeg's mpegtsenc
	// cadence): one-frame PES made the demuxer's audio delivery
	// bursty against the video FIFO backpressure.
	var aBatch []byte
	var aBatchPTS int64
	aBatchN := 0
	flushAudio := func() error {
		if aBatchN == 0 {
			return nil
		}
		err := em.emit(0x102, 0xC0, aBatch, aBatchPTS, aBatchPTS, false)
		aBatch = aBatch[:0]
		aBatchN = 0
		return err
	}
	for _, ts := range all {
		if ts.tr.isVideo {
			payload := annexB(ts.tr, ts.s, data[ts.s.offset:ts.s.offset+int64(ts.s.size)])
			if err := em.emit(0x101, 0xE0, payload, ts.cts90, ts.dts90, ts.cts90 != ts.dts90); err != nil {
				return err
			}
		} else {
			if aBatchN == 0 {
				aBatchPTS = ts.cts90
			}
			aBatch = append(aBatch, adtsFrame(ts.tr, data[ts.s.offset:ts.s.offset+int64(ts.s.size)])...)
			aBatchN++
			if aBatchN >= 10 {
				if err := flushAudio(); err != nil {
					return err
				}
			}
		}
	}
	return flushAudio()
}

var errNotFaststart = fmt.Errorf("mp4 not faststart (moov after mdat)")

const maxMoovBytes = 8 << 20

// readMoovStreaming walks top-level boxes until moov and returns
// its body plus the stream offset just past it. Hitting mdat (or
// a to-EOF box) first means moov-at-end: errNotFaststart, having
// written nothing anywhere (the caller may fall back).
func readMoovStreaming(r io.Reader) ([]byte, int64, error) {
	var pos int64
	for {
		var hdr [16]byte
		if _, err := io.ReadFull(r, hdr[:8]); err != nil {
			return nil, 0, fmt.Errorf("read box header: %w", err)
		}
		size := int64(binary.BigEndian.Uint32(hdr[:4]))
		typ := string(hdr[4:8])
		hdrLen := int64(8)
		if size == 1 {
			if _, err := io.ReadFull(r, hdr[8:16]); err != nil {
				return nil, 0, fmt.Errorf("read largesize: %w", err)
			}
			size = int64(binary.BigEndian.Uint64(hdr[8:16]))
			hdrLen = 16
		} else if size == 0 {
			return nil, 0, errNotFaststart
		}
		if size < hdrLen {
			return nil, 0, fmt.Errorf("bad box %s size %d", typ, size)
		}
		bodyLen := size - hdrLen
		if typ == "moov" {
			if bodyLen > maxMoovBytes {
				return nil, 0, fmt.Errorf("moov too large %d", bodyLen)
			}
			body := make([]byte, bodyLen)
			if _, err := io.ReadFull(r, body); err != nil {
				return nil, 0, fmt.Errorf("read moov: %w", err)
			}
			return body, pos + size, nil
		}
		if typ == "mdat" {
			return nil, 0, errNotFaststart
		}
		if _, err := io.CopyN(io.Discard, r, bodyLen); err != nil {
			return nil, 0, fmt.Errorf("skip box %s: %w", typ, err)
		}
		pos += size
	}
}

// streamRemuxMP4ToTS remuxes a faststart MP4 incrementally: samples
// are read in file order and emitted in DTS order (bounded reorder
// window), so arbitrarily large inputs stream with O(window)
// memory and no disk cache. errNotFaststart before any output
// when moov follows mdat.
func streamRemuxMP4ToTS(in io.Reader, out io.Writer) error {
	moovBody, pos, err := readMoovStreaming(in)
	if err != nil {
		return err
	}
	tracks, err := parseMoovTracks(moovBody)
	if err != nil {
		return err
	}
	all := buildTimed(tracks)
	if len(all) == 0 {
		return fmt.Errorf("no samples")
	}
	em, err := newTSEmitter(out, all[0].dts90)
	if err != nil {
		return err
	}
	byOffset := append([]timedSample(nil), all...)
	sort.SliceStable(byOffset, func(i, j int) bool { return byOffset[i].s.offset < byOffset[j].s.offset })
	trackIdx := make(map[*track]int, len(tracks))
	for i, tr := range tracks {
		trackIdx[tr] = i
	}
	type unit struct {
		pid     uint16
		sid     byte
		payload []byte
		pts     int64
		dts     int64
		hasDTS  bool
	}
	queues := make([][]unit, len(tracks))
	emitReady := func(final bool) error {
		for {
			best := -1
			var bestDTS int64
			allNonEmpty := true
			long := false
			for ti := range queues {
				if len(queues[ti]) == 0 {
					allNonEmpty = false
					continue
				}
				if len(queues[ti]) > 64 {
					long = true
				}
				if best < 0 || queues[ti][0].dts < bestDTS {
					best = ti
					bestDTS = queues[ti][0].dts
				}
			}
			if best < 0 {
				return nil
			}
			if !final && !allNonEmpty && !long {
				return nil
			}
			u := queues[best][0]
			queues[best] = queues[best][1:]
			if err := em.emit(u.pid, u.sid, u.payload, u.pts, u.dts, u.hasDTS); err != nil {
				return err
			}
		}
	}
	var aBatch []byte
	var aBatchPTS int64
	var aBatchTrack *track
	aBatchN := 0
	flushAudioUnit := func() {
		if aBatchN == 0 {
			return
		}
		payload := append([]byte(nil), aBatch...)
		ti := trackIdx[aBatchTrack]
		queues[ti] = append(queues[ti], unit{0x102, 0xC0, payload, aBatchPTS, aBatchPTS, false})
		aBatch = aBatch[:0]
		aBatchN = 0
		aBatchTrack = nil
	}
	for _, ts := range byOffset {
		if ts.s.offset < pos {
			return fmt.Errorf("sample offset %d behind stream pos %d", ts.s.offset, pos)
		}
		if skip := ts.s.offset - pos; skip > 0 {
			n, err := io.CopyN(io.Discard, in, skip)
			if err != nil {
				return fmt.Errorf("skip to sample: %w", err)
			}
			pos += n
		}
		payload := make([]byte, ts.s.size)
		if _, err := io.ReadFull(in, payload); err != nil {
			return fmt.Errorf("read sample: %w", err)
		}
		pos += int64(ts.s.size)
		if ts.tr.isVideo {
			ti := trackIdx[ts.tr]
			queues[ti] = append(queues[ti], unit{0x101, 0xE0, annexB(ts.tr, ts.s, payload),
				ts.cts90, ts.dts90, ts.cts90 != ts.dts90})
		} else {
			if aBatchN == 0 {
				aBatchPTS = ts.cts90
				aBatchTrack = ts.tr
			}
			aBatch = append(aBatch, adtsFrame(ts.tr, payload)...)
			aBatchN++
			if aBatchN >= 10 {
				flushAudioUnit()
			}
		}
		if err := emitReady(false); err != nil {
			return err
		}
	}
	flushAudioUnit()
	return emitReady(true)
}

func remuxFile(inPath, outPath string) error {
	in, err := os.Open(inPath)
	if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.Create(outPath)
	if err != nil {
		return err
	}
	defer out.Close()
	return remuxMP4ToTS(in, out)
}
