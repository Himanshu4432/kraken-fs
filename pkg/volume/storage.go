package volume

import (
	"encoding/binary"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"sync"
)

type IndexValue struct {
	Offset int64
	Size   uint32
}

type Volume struct {
	mu       sync.RWMutex
	ID       uint32
	dir      string
	datPath  string
	idxPath  string
	datFile  *os.File
	idxFile  *os.File
	writePos int64
	Index    map[uint64]IndexValue
}

func NewVolume(dir string, id uint32) *Volume {
	return &Volume{
		ID:      id,
		dir:     dir,
		datPath: filepath.Join(dir, fmt.Sprintf("%d.dat", id)),
		idxPath: filepath.Join(dir, fmt.Sprintf("%d.idx", id)),
		Index:   make(map[uint64]IndexValue),
	}
}

func (v *Volume) Open() error {
	v.mu.Lock()
	defer v.mu.Unlock()

	if err := os.MkdirAll(v.dir, 0755); err != nil {
		return fmt.Errorf("failed to create volume directory: %w", err)
	}

	var err error
	v.datFile, err = os.OpenFile(v.datPath, os.O_RDWR|os.O_CREATE, 0644)
	if err != nil {
		return fmt.Errorf("failed to open data file %s: %w", v.datPath, err)
	}

	pos, err := v.datFile.Seek(0, io.SeekEnd)
	if err != nil {
		v.datFile.Close()
		return fmt.Errorf("failed to seek data file: %w", err)
	}
	v.writePos = pos

	return nil
}

func (v *Volume) Close() error {
	v.mu.Lock()
	defer v.mu.Unlock()

	if v.datFile != nil {
		v.datFile.Close()
	}
	if v.idxFile != nil {
		v.idxFile.Close()
	}
	return nil
}

func (v *Volume) WriteRecord(key uint64, cookie uint32, data []byte) (offset int64, recordSize uint32, err error) {
	v.mu.Lock()
	defer v.mu.Unlock()

	dataSize := uint32(len(data))
	recordSize = 4 + 8 + 4 + 4 + dataSize

	header := make([]byte, 20)
	binary.BigEndian.PutUint32(header[0:4], recordSize-4)
	binary.BigEndian.PutUint64(header[4:12], key)
	binary.BigEndian.PutUint32(header[12:16], cookie)
	binary.BigEndian.PutUint32(header[16:20], dataSize)

	offset = v.writePos

	if _, err := v.datFile.WriteAt(header, offset); err != nil {
		return 0, 0, fmt.Errorf("failed to write record header: %w", err)
	}

	if _, err := v.datFile.WriteAt(data, offset+20); err != nil {
		return 0, 0, fmt.Errorf("failed to write record data: %w", err)
	}

	v.writePos += int64(recordSize)
	return offset, recordSize, nil
}
