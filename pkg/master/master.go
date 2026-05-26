package master

import (
	"encoding/json"
	"log"
	"math/rand"
	"net/http"
	"sync"
	"time"

	"github.com/Himanshu4432/krakenfs/pkg/models"
)

type Master struct {
	mu            sync.RWMutex
	volumeServers map[string]*models.VolumeServerInfo
	volumeLayout  map[uint32][]string
	nextFileKey   uint64
	rand          *rand.Rand
}

func NewMaster() *Master {
	return &Master{
		volumeServers: make(map[string]*models.VolumeServerInfo),
		volumeLayout:  make(map[uint32][]string),
		nextFileKey:   1,
		rand:          rand.New(rand.NewSource(time.Now().UnixNano())),
	}
}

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

	serverInfo := &models.VolumeServerInfo{
		URL:       req.URL,
		PublicURL: req.PublicURL,
		Volumes:   req.Volumes,
	}
	m.volumeServers[req.URL] = serverInfo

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
