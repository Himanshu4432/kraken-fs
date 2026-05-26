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

	v.idxFile, err = os.OpenFile(v.idxPath, os.O_RDWR|os.O_CREATE, 0644)
	if err != nil {
		v.datFile.Close()
		return fmt.Errorf("failed to open index file %s: %w", v.idxPath, err)
	}

	if err := v.loadIndex(); err != nil {
		v.datFile.Close()
		v.idxFile.Close()
		return fmt.Errorf("failed to load index: %w", err)
	}

	return nil
}

func (v *Volume) loadIndex() error {
	if _, err := v.idxFile.Seek(0, io.SeekStart); err != nil {
		return err
	}

	buf := make([]byte, 16)
	for {
		_, err := io.ReadFull(v.idxFile, buf)
		if err == io.EOF || err == io.ErrUnexpectedEOF {
			break
		}
		if err != nil {
			return err
		}

		key := binary.BigEndian.Uint64(buf[0:8])
		offset := int64(binary.BigEndian.Uint32(buf[8:12])) * 8
		size := binary.BigEndian.Uint32(buf[12:16])

		if size == 0 {
			delete(v.Index, key)
		} else {
			v.Index[key] = IndexValue{
				Offset: offset,
				Size:   size,
			}
		}
	}

	_, err := v.idxFile.Seek(0, io.SeekEnd)
	return err
}

func (v *Volume) writeIndex(key uint64, offset int64, size uint32) error {
	buf := make([]byte, 16)
	binary.BigEndian.PutUint64(buf[0:8], key)
	binary.BigEndian.PutUint32(buf[8:12], uint32(offset/8))
	binary.BigEndian.PutUint32(buf[12:16], size)

	_, err := v.idxFile.Write(buf)
	return err
}

func (v *Volume) Close() error {
	v.mu.Lock()
	defer v.mu.Unlock()

	var errDat, errIdx error
	if v.datFile != nil {
		errDat = v.datFile.Close()
	}
	if v.idxFile != nil {
		errIdx = v.idxFile.Close()
	}

	if errDat != nil {
		return errDat
	}
	return errIdx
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

	if err := v.writeIndex(key, offset, recordSize); err != nil {
		return 0, 0, fmt.Errorf("failed to write index entry: %w", err)
	}

	v.Index[key] = IndexValue{
		Offset: offset,
		Size:   recordSize,
	}

	v.writePos += int64(recordSize)
	return offset, recordSize, nil
}

func (v *Volume) ReadRecord(key uint64, cookie uint32) ([]byte, error) {
	v.mu.RLock()
	defer v.mu.RUnlock()

	val, exists := v.Index[key]
	if !exists || val.Size == 0 {
		return nil, fmt.Errorf("file key %d not found", key)
	}

	header := make([]byte, 20)
	if _, err := v.datFile.ReadAt(header, val.Offset); err != nil {
		return nil, fmt.Errorf("failed to read record header: %w", err)
	}

	storedCookie := binary.BigEndian.Uint32(header[12:16])
	if storedCookie != cookie {
		return nil, fmt.Errorf("cookie mismatch: authentication failed")
	}

	dataSize := binary.BigEndian.Uint32(header[16:20])
	data := make([]byte, dataSize)

	if _, err := v.datFile.ReadAt(data, val.Offset+20); err != nil {
		return nil, fmt.Errorf("failed to read record data payload: %w", err)
	}

	return data, nil
}

func (v *Volume) DeleteRecord(key uint64) error {
	v.mu.Lock()
	defer v.mu.Unlock()

	val, exists := v.Index[key]
	if !exists || val.Size == 0 {
		return fmt.Errorf("file key %d not found or already deleted", key)
	}

	if err := v.writeIndex(key, 0, 0); err != nil {
		return fmt.Errorf("failed to write deletion tombstone to index: %w", err)
	}

	delete(v.Index, key)
	return nil
}
