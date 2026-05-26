package master

import (
	"encoding/json"
	"fmt"
	"log"
	"math/rand"
	"net/http"
	"strconv"
	"sync"
	"time"

	"github.com/Himanshu4432/krakenfs/pkg/models"
)

// Master represents the metadata coordinator node.
type Master struct {
	mu            sync.RWMutex
	volumeServers map[string]*models.VolumeServerInfo // Map of Server URL -> Server Info
	volumeLayout  map[uint32][]string                 // Map of VolumeID -> slice of Server URLs hosting it
	nextFileKey   uint64                              // Incremental key generator for file allocation
	rand          *rand.Rand
}

// NewMaster creates a new initialized Master instance.
func NewMaster() *Master {
	return &Master{
		volumeServers: make(map[string]*models.VolumeServerInfo),
		volumeLayout:  make(map[uint32][]string),
		nextFileKey:   1,
		rand:          rand.New(rand.NewSource(time.Now().UnixNano())),
	}
}

// JoinHandler registers or updates volume server records.
func (m *Master) JoinHandler(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		http.Error(w, "Method not allowed", http.StatusMethodNotAllowed)
		return
	}

	var req models.VolumeJoinRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, "Bad request", http.StatusBadRequest)
		return
	}

	m.mu.Lock()
	defer m.mu.Unlock()

	// Register or update the server info
	serverInfo := &models.VolumeServerInfo{
		URL:       req.URL,
		PublicURL: req.PublicURL,
		Volumes:   req.Volumes,
	}
	m.volumeServers[req.URL] = serverInfo

	// Update volume layout index
	for _, vol := range req.Volumes {
		servers := m.volumeLayout[vol.VolumeID]
		found := false
		for _, s := range servers {
			if s == req.URL {
				found = true
				break
			}
		}
		if !found {
			m.volumeLayout[vol.VolumeID] = append(servers, req.URL)
		}
	}

	log.Printf("Volume Server registered: %s with %d volumes", req.URL, len(req.Volumes))

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(models.VolumeJoinResponse{Status: "ok"})
}

// AssignHandler allocates a new FileID and selects a volume server for upload.
func (m *Master) AssignHandler(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost && r.Method != http.MethodGet {
		http.Error(w, "Method not allowed", http.StatusMethodNotAllowed)
		return
	}

	m.mu.Lock()
	defer m.mu.Unlock()

	if len(m.volumeServers) == 0 {
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(models.AssignResponse{Error: "No volume servers registered"})
		return
	}

	// Select a random volume server and one of its volumes
	var selectedServer *models.VolumeServerInfo
	var selectedVolume uint32
	
	// Convert map to slice to pick a random server
	servers := make([]*models.VolumeServerInfo, 0, len(m.volumeServers))
	for _, s := range m.volumeServers {
		if len(s.Volumes) > 0 {
			servers = append(servers, s)
		}
	}

	if len(servers) == 0 {
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(models.AssignResponse{Error: "No active volumes found"})
		return
	}

	selectedServer = servers[m.rand.Intn(len(servers))]
	selectedVolume = selectedServer.Volumes[m.rand.Intn(len(selectedServer.Volumes))].VolumeID

	// Generate file key and cookie
	fileKey := m.nextFileKey
	m.nextFileKey++
	cookie := m.rand.Uint32()

	fid := models.FileID{
		VolumeID: selectedVolume,
		FileKey:  fileKey,
		Cookie:   cookie,
	}

	resp := models.AssignResponse{
		FileID:    fid.String(),
		URL:       selectedServer.URL,
		PublicURL: selectedServer.PublicURL,
		Count:     1,
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(resp)
}

// LookupHandler returns the URL of the volume server(s) hosting a given volume ID.
func (m *Master) LookupHandler(w http.ResponseWriter, r *http.Request) {
	volIDStr := r.URL.Query().Get("volumeId")
	if volIDStr == "" {
		http.Error(w, "Missing volumeId parameter", http.StatusBadRequest)
		return
	}

	volID64, err := strconv.ParseUint(volIDStr, 10, 32)
	if err != nil {
		http.Error(w, "Invalid volumeId parameter", http.StatusBadRequest)
		return
	}
	volID := uint32(volID64)

	m.mu.RLock()
	defer m.mu.RUnlock()

	serverURLs, exists := m.volumeLayout[volID]
	if !exists || len(serverURLs) == 0 {
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(models.LookupResponse{Error: fmt.Sprintf("Volume %d not found", volID)})
		return
	}

	locations := make([]models.VolumeLocation, 0, len(serverURLs))
	for _, url := range serverURLs {
		if srv, ok := m.volumeServers[url]; ok {
			locations = append(locations, models.VolumeLocation{
				URL:       srv.URL,
				PublicURL: srv.PublicURL,
			})
		}
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(models.LookupResponse{
		VolumeID:  volID,
		Locations: locations,
	})
}

// StatusHandler lists all active volume servers and registered volume stats.
func (m *Master) StatusHandler(w http.ResponseWriter, r *http.Request) {
	m.mu.RLock()
	defer m.mu.RUnlock()

	servers := make([]models.VolumeServerInfo, 0, len(m.volumeServers))
	for _, srv := range m.volumeServers {
		servers = append(servers, *srv)
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(models.DirStatusResponse{
		VolumeServers: servers,
		TotalVolumes:  len(m.volumeLayout),
	})
}

// RegisterRoutes registers the master API routes with the HTTP server.
func (m *Master) RegisterRoutes(mux *http.ServeMux) {
	mux.HandleFunc("/volume/join", m.JoinHandler)
	mux.HandleFunc("/dir/assign", m.AssignHandler)
	mux.HandleFunc("/dir/lookup", m.LookupHandler)
	mux.HandleFunc("/dir/status", m.StatusHandler)
}
