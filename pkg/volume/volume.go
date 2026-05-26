package volume

import (
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"strconv"
	"strings"
	"sync"
)

type VolumeServer struct {
	mu        sync.RWMutex
	dir       string
	port      int
	masterURL string
	volumes   map[uint32]*Volume
}

func NewVolumeServer(dir string, port int, masterURL string) *VolumeServer {
	return &VolumeServer{
		dir:       dir,
		port:      port,
		masterURL: masterURL,
		volumes:   make(map[uint32]*Volume),
	}
}

func (vs *VolumeServer) AddVolume(volumeID uint32) error {
	vs.mu.Lock()
	defer vs.mu.Unlock()

	if _, exists := vs.volumes[volumeID]; exists {
		return nil
	}

	vol := NewVolume(vs.dir, volumeID)
	if err := vol.Open(); err != nil {
		return err
	}

	vs.volumes[volumeID] = vol
	return nil
}

func (vs *VolumeServer) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	path := strings.Trim(r.URL.Path, "/")
	parts := strings.Split(path, "/")
	if len(parts) != 2 {
		http.Error(w, "Bad request. Path must be /<volumeId>/<fileKey>", http.StatusBadRequest)
		return
	}

	volID64, err := strconv.ParseUint(parts[0], 10, 32)
	if err != nil {
		http.Error(w, "Invalid Volume ID", http.StatusBadRequest)
		return
	}
	volumeID := uint32(volID64)

	fileKey, err := strconv.ParseUint(parts[1], 16, 64)
	if err != nil {
		http.Error(w, "Invalid File Key", http.StatusBadRequest)
		return
	}

	cookieStr := r.URL.Query().Get("cookie")
	if cookieStr == "" {
		http.Error(w, "Missing cookie query parameter", http.StatusBadRequest)
		return
	}
	cookie64, err := strconv.ParseUint(cookieStr, 16, 32)
	if err != nil {
		http.Error(w, "Invalid cookie parameter", http.StatusBadRequest)
		return
	}
	cookie := uint32(cookie64)

	vs.mu.RLock()
	vol, exists := vs.volumes[volumeID]
	vs.mu.RUnlock()

	if !exists {
		http.Error(w, fmt.Sprintf("Volume %d not found on this server", volumeID), http.StatusNotFound)
		return
	}

	switch r.Method {
	case http.MethodPost:
		vs.handleUpload(w, r, vol, fileKey, cookie)
	case http.MethodGet:
		vs.handleDownload(w, r, vol, fileKey, cookie)
	case http.MethodDelete:
		vs.handleDelete(w, r, vol, fileKey, cookie)
	default:
		http.Error(w, "Method not allowed", http.StatusMethodNotAllowed)
	}
}

func (vs *VolumeServer) handleUpload(w http.ResponseWriter, r *http.Request, vol *Volume, key uint64, cookie uint32) {
	data, err := io.ReadAll(r.Body)
	if err != nil {
		http.Error(w, "Failed to read request body", http.StatusInternalServerError)
		return
	}

	offset, size, err := vol.WriteRecord(key, cookie, data)
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to write to volume: %v", err), http.StatusInternalServerError)
		return
	}

	log.Printf("Stored record: volume=%d key=%x size=%d offset=%d", vol.ID, key, size, offset)

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(map[string]interface{}{
		"size":   size,
		"offset": offset,
		"status": "ok",
	})
}

func (vs *VolumeServer) handleDownload(w http.ResponseWriter, r *http.Request, vol *Volume, key uint64, cookie uint32) {
	data, err := vol.ReadRecord(key, cookie)
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to retrieve record: %v", err), http.StatusNotFound)
		return
	}

	w.Header().Set("Content-Type", "application/octet-stream")
	w.Header().Set("Content-Length", strconv.Itoa(len(data)))
	w.Write(data)
}

func (vs *VolumeServer) handleDelete(w http.ResponseWriter, r *http.Request, vol *Volume, key uint64, cookie uint32) {
	_, err := vol.ReadRecord(key, cookie)
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to authenticate or locate record for deletion: %v", err), http.StatusNotFound)
		return
	}

	if err := vol.DeleteRecord(key); err != nil {
		http.Error(w, fmt.Sprintf("Failed to delete record: %v", err), http.StatusInternalServerError)
		return
	}

	log.Printf("Deleted record: volume=%d key=%x", vol.ID, key)

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(map[string]interface{}{
		"status": "ok",
	})
}
