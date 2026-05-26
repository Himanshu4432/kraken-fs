package volume

import (
	"encoding/binary"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"sync"
)

// IndexValue represents the location and size of a file record in the .dat file.
type IndexValue struct {
	Offset int64  // Byte offset in the .dat file
	Size   uint32 // Total size of the record on disk
}

// Volume represents a single volume container storing sequential data blocks.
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

// NewVolume creates a new Volume instance.
func NewVolume(dir string, id uint32) *Volume {
	return &Volume{
		ID:      id,
		dir:     dir,
		datPath: filepath.Join(dir, fmt.Sprintf("%d.dat", id)),
		idxPath: filepath.Join(dir, fmt.Sprintf("%d.idx", id)),
		Index:   make(map[uint64]IndexValue),
	}
}

// Open initializes and opens the volume dat and idx files, loading index into memory.
func (v *Volume) Open() error {
	v.mu.Lock()
	defer v.mu.Unlock()

	// Ensure directory exists
	if err := os.MkdirAll(v.dir, 0755); err != nil {
		return fmt.Errorf("failed to create volume directory: %w", err)
	}

	// Open data file
	var err error
	v.datFile, err = os.OpenFile(v.datPath, os.O_RDWR|os.O_CREATE, 0644)
	if err != nil {
		return fmt.Errorf("failed to open data file %s: %w", v.datPath, err)
	}

	// Seek to end to get current write position
	pos, err := v.datFile.Seek(0, io.SeekEnd)
	if err != nil {
		v.datFile.Close()
		return fmt.Errorf("failed to seek data file: %w", err)
	}
	v.writePos = pos

	// Open index file
	v.idxFile, err = os.OpenFile(v.idxPath, os.O_RDWR|os.O_CREATE, 0644)
	if err != nil {
		v.datFile.Close()
		return fmt.Errorf("failed to open index file %s: %w", v.idxPath, err)
	}

	// Load index entries into memory
	if err := v.loadIndex(); err != nil {
		v.datFile.Close()
		v.idxFile.Close()
		return fmt.Errorf("failed to load index: %w", err)
	}

	return nil
}

// loadIndex reads the index file sequentially and populates the in-memory map.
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

		// A size of 0 indicates a deletion tombstone in our index
		if size == 0 {
			delete(v.Index, key)
		} else {
			v.Index[key] = IndexValue{
				Offset: offset,
				Size:   size,
			}
		}
	}

	// Seek index file to end for future append writes
	_, err := v.idxFile.Seek(0, io.SeekEnd)
	return err
}

// writeIndex appends a 16-byte index entry to the index file (.idx).
func (v *Volume) writeIndex(key uint64, offset int64, size uint32) error {
	buf := make([]byte, 16)
	binary.BigEndian.PutUint64(buf[0:8], key)
	binary.BigEndian.PutUint32(buf[8:12], uint32(offset/8)) // Store offset in 8-byte intervals
	binary.BigEndian.PutUint32(buf[12:16], size)

	_, err := v.idxFile.Write(buf)
	return err
}

// Close releases the resources held by the volume.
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

// MaxVolumeSize defines the maximum size of a single volume (.dat file) to prevent disk exhaustion.
// It is set to 8 GB for our system.
const MaxVolumeSize = 8 * 1024 * 1024 * 1024

// WriteRecord appends a file record to the sequential data file (.dat) and index.
// Format: [Size: 4B][Key: 8B][Cookie: 4B][DataSize: 4B][Data: DataSize Bytes]
func (v *Volume) WriteRecord(key uint64, cookie uint32, data []byte) (offset int64, recordSize uint32, err error) {
	v.mu.Lock()
	defer v.mu.Unlock()

	dataSize := uint32(len(data))
	recordSize = 4 + 8 + 4 + 4 + dataSize // size field + key + cookie + dataSize field + data

	// Concurrency safety check: Ensure volume bounds are respected
	if v.writePos+int64(recordSize) > MaxVolumeSize {
		return 0, 0, fmt.Errorf("volume size limit exceeded (max %d bytes)", MaxVolumeSize)
	}

	header := make([]byte, 20)
	binary.BigEndian.PutUint32(header[0:4], recordSize-4) // size field excludes its own 4 bytes
	binary.BigEndian.PutUint64(header[4:12], key)
	binary.BigEndian.PutUint32(header[12:16], cookie)
	binary.BigEndian.PutUint32(header[16:20], dataSize)

	offset = v.writePos

	// Write header
	if _, err := v.datFile.WriteAt(header, offset); err != nil {
		return 0, 0, fmt.Errorf("failed to write record header: %w", err)
	}

	// Write payload
	if _, err := v.datFile.WriteAt(data, offset+20); err != nil {
		return 0, 0, fmt.Errorf("failed to write record data: %w", err)
	}

	// Write to .idx file
	if err := v.writeIndex(key, offset, recordSize); err != nil {
		return 0, 0, fmt.Errorf("failed to write index entry: %w", err)
	}

	// Update in-memory index map
	v.Index[key] = IndexValue{
		Offset: offset,
		Size:   recordSize,
	}

	v.writePos += int64(recordSize)
	return offset, recordSize, nil
}

// ReadRecord retrieves a file record content using index lookup and cookie validation.
func (v *Volume) ReadRecord(key uint64, cookie uint32) ([]byte, error) {
	v.mu.RLock()
	defer v.mu.RUnlock()

	val, exists := v.Index[key]
	if !exists || val.Size == 0 {
		return nil, fmt.Errorf("file key %d not found", key)
	}

	// Read record header: [Size: 4B][Key: 8B][Cookie: 4B][DataSize: 4B]
	header := make([]byte, 20)
	if _, err := v.datFile.ReadAt(header, val.Offset); err != nil {
		return nil, fmt.Errorf("failed to read record header: %w", err)
	}

	// Verify cookie
	storedCookie := binary.BigEndian.Uint32(header[12:16])
	if storedCookie != cookie {
		return nil, fmt.Errorf("cookie mismatch: authentication failed")
	}

	dataSize := binary.BigEndian.Uint32(header[16:20])
	data := make([]byte, dataSize)

	// Read data payload
	if _, err := v.datFile.ReadAt(data, val.Offset+20); err != nil {
		return nil, fmt.Errorf("failed to read record data payload: %w", err)
	}

	return data, nil
}

// DeleteRecord marks a key as deleted in memory and appends a tombstone to the index file.
func (v *Volume) DeleteRecord(key uint64) error {
	v.mu.Lock()
	defer v.mu.Unlock()

	val, exists := v.Index[key]
	if !exists || val.Size == 0 {
		return fmt.Errorf("file key %d not found or already deleted", key)
	}

	// Append deletion tombstone to the index file (offset 0, size 0)
	if err := v.writeIndex(key, 0, 0); err != nil {
		return fmt.Errorf("failed to write deletion tombstone to index: %w", err)
	}

	// Delete from in-memory map
	delete(v.Index, key)
	return nil
}
