package volume

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"strconv"
	"strings"
	"sync"
	"time"

	"github.com/Himanshu4432/krakenfs/pkg/models"
)

// VolumeServer hosts multiple Volume containers and provides an HTTP interface.
type VolumeServer struct {
	mu        sync.RWMutex
	dir       string
	port      int
	masterURL string
	volumes   map[uint32]*Volume
}

// NewVolumeServer creates a new VolumeServer instance.
func NewVolumeServer(dir string, port int, masterURL string) *VolumeServer {
	return &VolumeServer{
		dir:       dir,
		port:      port,
		masterURL: masterURL,
		volumes:   make(map[uint32]*Volume),
	}
}

// AddVolume initializes and opens a Volume inside the server.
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

// ServeHTTP handles incoming REST requests and routes them by volume and key.
func (vs *VolumeServer) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	// Paths should look like /<volumeId>/<fileKey>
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

// handleUpload reads data from request body and stores it sequentially.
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

// handleDownload retrieves data block from volume and streams it back.
func (vs *VolumeServer) handleDownload(w http.ResponseWriter, r *http.Request, vol *Volume, key uint64, cookie uint32) {
	data, err := vol.ReadRecord(key, cookie)
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to retrieve record: %v", err), http.StatusNotFound)
		return
	}

	// Set generic content type; caller/filer can set specific type if they want
	w.Header().Set("Content-Type", "application/octet-stream")
	w.Header().Set("Content-Length", strconv.Itoa(len(data)))
	w.Write(data)
}

// handleDelete marks a data block as deleted.
func (vs *VolumeServer) handleDelete(w http.ResponseWriter, r *http.Request, vol *Volume, key uint64, cookie uint32) {
	// First read record to verify cookie before deleting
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

// RegisterWithMaster contacts the Master node to join the storage cluster.
func (vs *VolumeServer) RegisterWithMaster() error {
	vs.mu.RLock()
	vols := make([]models.VolumeInfo, 0, len(vs.volumes))
	for id, vol := range vs.volumes {
		vol.mu.RLock()
		writePos := vol.writePos
		vol.mu.RUnlock()
		vols = append(vols, models.VolumeInfo{
			VolumeID: id,
			Size:     uint64(writePos),
		})
	}
	vs.mu.RUnlock()

	req := models.VolumeJoinRequest{
		URL:       fmt.Sprintf("http://localhost:%d", vs.port),
		PublicURL: fmt.Sprintf("http://localhost:%d", vs.port),
		Volumes:   vols,
	}

	reqBytes, err := json.Marshal(req)
	if err != nil {
		return err
	}

	resp, err := http.Post(vs.masterURL+"/volume/join", "application/json", bytes.NewBuffer(reqBytes))
	if err != nil {
		return fmt.Errorf("master join HTTP request failed: %w", err)
	}
	defer resp.Body.Close()

	if resp.StatusCode != http.StatusOK {
		body, _ := io.ReadAll(resp.Body)
		return fmt.Errorf("master join status error: %d - %s", resp.StatusCode, string(body))
	}

	var joinResp models.VolumeJoinResponse
	if err := json.NewDecoder(resp.Body).Decode(&joinResp); err != nil {
		return err
	}

	if joinResp.Error != "" {
		return fmt.Errorf("master join failed: %s", joinResp.Error)
	}

	log.Printf("Successfully registered with master at %s", vs.masterURL)
	return nil
}

// StartHeartbeat begins a periodic registration heartbeat loop.
func (vs *VolumeServer) StartHeartbeat(stopChan chan struct{}, interval time.Duration) {
	ticker := time.NewTicker(interval)
	defer ticker.Stop()

	// Initial registration
	if err := vs.RegisterWithMaster(); err != nil {
		log.Printf("Heartbeat initial registration failed: %v", err)
	}

	for {
		select {
		case <-ticker.C:
			if err := vs.RegisterWithMaster(); err != nil {
				log.Printf("Heartbeat update failed: %v", err)
			}
		case <-stopChan:
			log.Println("Stopping heartbeat sync loop.")
			return
		}
	}
}
