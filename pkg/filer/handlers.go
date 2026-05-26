package filer

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"strings"

	"github.com/Himanshu4432/krakenfs/pkg/models"
)

// ServeHTTP implements the http.Handler interface for routing path operations.
func (f *Filer) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	path := r.URL.Path

	switch r.Method {
	case http.MethodPost:
		f.handleUpload(w, r, path)
	case http.MethodGet:
		f.handleDownload(w, r, path)
	case http.MethodDelete:
		f.handleDelete(w, r, path)
	default:
		http.Error(w, "Method not allowed", http.StatusMethodNotAllowed)
	}
}

// handleUpload uploads raw request body to an assigned volume server and records path.
func (f *Filer) handleUpload(w http.ResponseWriter, r *http.Request, path string) {
	if strings.HasSuffix(path, "/") {
		http.Error(w, "Cannot upload a file to a directory path ending with '/'", http.StatusBadRequest)
		return
	}

	data, err := io.ReadAll(r.Body)
	if err != nil {
		http.Error(w, "Failed to read request body", http.StatusInternalServerError)
		return
	}

	// 1. Request allocation from Master
	assignURL := fmt.Sprintf("%s/dir/assign", f.masterURL)
	resp, err := http.Post(assignURL, "application/json", nil)
	if err != nil {
		http.Error(w, fmt.Sprintf("Master assign request failed: %v", err), http.StatusBadGateway)
		return
	}
	defer resp.Body.Close()

	var assignResp models.AssignResponse
	if err := json.NewDecoder(resp.Body).Decode(&assignResp); err != nil {
		http.Error(w, "Failed to decode assign response", http.StatusInternalServerError)
		return
	}

	if assignResp.Error != "" {
		http.Error(w, fmt.Sprintf("Master allocation error: %s", assignResp.Error), http.StatusServiceUnavailable)
		return
	}

	// Parse file ID to get key and cookie
	fid, err := models.ParseFileID(assignResp.FileID)
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to parse allocated FileID: %v", err), http.StatusInternalServerError)
		return
	}

	// 2. Upload block directly to the designated Volume server
	// Route: POST /<volume_id>/<file_key>?cookie=<cookie>
	targetURL := fmt.Sprintf("%s/%d/%016x?cookie=%08x", assignResp.URL, fid.VolumeID, fid.FileKey, fid.Cookie)
	
	uploadReq, err := http.NewRequest(http.MethodPost, targetURL, bytes.NewReader(data))
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to construct upload request: %v", err), http.StatusInternalServerError)
		return
	}
	uploadReq.Header.Set("Content-Type", "application/octet-stream")

	uploadResp, err := http.DefaultClient.Do(uploadReq)
	if err != nil {
		http.Error(w, fmt.Sprintf("Volume server upload failed: %v", err), http.StatusBadGateway)
		return
	}
	defer uploadResp.Body.Close()

	if uploadResp.StatusCode != http.StatusOK {
		respBody, _ := io.ReadAll(uploadResp.Body)
		http.Error(w, fmt.Sprintf("Volume server rejected upload (status %d): %s", uploadResp.StatusCode, string(respBody)), http.StatusInternalServerError)
		return
	}

	// 3. Register path mapping inside directory tree
	if err := f.Insert(path, false, assignResp.FileID); err != nil {
		http.Error(w, fmt.Sprintf("Metadata update failed: %v", err), http.StatusInternalServerError)
		return
	}

	// 4. Save metadata tree to disk
	if err := f.Save(); err != nil {
		log.Printf("Warning: Failed to save metadata to disk: %v", err)
	}

	log.Printf("Uploaded: path=%s -> fid=%s", path, assignResp.FileID)

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(map[string]interface{}{
		"status": "ok",
		"fid":    assignResp.FileID,
		"path":   path,
		"size":   len(data),
	})
}

// lookupVolumeServer contacts Master to find the Volume server address for a given volume ID.
func (f *Filer) lookupVolumeServer(volumeID uint32) (string, error) {
	lookupURL := fmt.Sprintf("%s/dir/lookup?volumeId=%d", f.masterURL, volumeID)
	resp, err := http.Get(lookupURL)
	if err != nil {
		return "", fmt.Errorf("master lookup failed: %w", err)
	}
	defer resp.Body.Close()

	if resp.StatusCode != http.StatusOK {
		return "", fmt.Errorf("master lookup returned status: %d", resp.StatusCode)
	}

	var lookupResp models.LookupResponse
	if err := json.NewDecoder(resp.Body).Decode(&lookupResp); err != nil {
		return "", err
	}

	if lookupResp.Error != "" {
		return "", fmt.Errorf("master lookup error: %s", lookupResp.Error)
	}

	if len(lookupResp.Locations) == 0 {
		return "", fmt.Errorf("no volume locations found for volume ID %d", volumeID)
	}

	// Pick the first available location
	return lookupResp.Locations[0].URL, nil
}

// handleDownload resolves a path to a FileID and streams it from the volume server.
func (f *Filer) handleDownload(w http.ResponseWriter, r *http.Request, path string) {
	entry, err := f.Lookup(path)
	if err != nil {
		http.Error(w, fmt.Sprintf("Not found: %v", err), http.StatusNotFound)
		return
	}

	if entry.IsDirectory {
		f.handleList(w, r, entry)
		return
	}

	// Resolve the FileID
	fid, err := models.ParseFileID(entry.FileID)
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to parse FileID: %v", err), http.StatusInternalServerError)
		return
	}

	// Retrieve volume server location
	volumeURL, err := f.lookupVolumeServer(fid.VolumeID)
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to locate volume: %v", err), http.StatusInternalServerError)
		return
	}

	// Fetch file from volume server
	targetURL := fmt.Sprintf("%s/%d/%016x?cookie=%08x", volumeURL, fid.VolumeID, fid.FileKey, fid.Cookie)
	volResp, err := http.Get(targetURL)
	if err != nil {
		http.Error(w, fmt.Sprintf("Failed to connect to volume server: %v", err), http.StatusBadGateway)
		return
	}
	defer volResp.Body.Close()

	if volResp.StatusCode != http.StatusOK {
		respBody, _ := io.ReadAll(volResp.Body)
		http.Error(w, fmt.Sprintf("Volume server error (status %d): %s", volResp.StatusCode, string(respBody)), http.StatusInternalServerError)
		return
	}

	// Copy headers and stream content
	w.Header().Set("Content-Type", volResp.Header.Get("Content-Type"))
	w.Header().Set("Content-Length", volResp.Header.Get("Content-Length"))
	io.Copy(w, volResp.Body)
}

// ChildInfo contains metadata for files and directories inside a directory.
type ChildInfo struct {
	Name        string `json:"name"`
	IsDirectory bool   `json:"is_dir"`
	FileID      string `json:"fid,omitempty"`
}

// handleList formats and returns the list of entries inside a directory.
func (f *Filer) handleList(w http.ResponseWriter, r *http.Request, entry *FilerEntry) {
	f.mu.RLock()
	defer f.mu.RUnlock()

	children := make([]ChildInfo, 0, len(entry.Children))
	for name, child := range entry.Children {
		children = append(children, ChildInfo{
			Name:        name,
			IsDirectory: child.IsDirectory,
			FileID:      child.FileID,
		})
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(map[string]interface{}{
		"path":     r.URL.Path,
		"children": children,
	})
}

// handleDelete deletes the mapped file or directory (recursively deleting from Filer tree).
func (f *Filer) handleDelete(w http.ResponseWriter, r *http.Request, path string) {
	entry, err := f.Lookup(path)
	if err != nil {
		http.Error(w, fmt.Sprintf("Not found: %v", err), http.StatusNotFound)
		return
	}

	// If it's a file, we clean up the storage from the Volume server
	if !entry.IsDirectory {
		fid, err := models.ParseFileID(entry.FileID)
		if err == nil {
			volumeURL, err := f.lookupVolumeServer(fid.VolumeID)
			if err == nil {
				// Fire DELETE request to volume server
				targetURL := fmt.Sprintf("%s/%d/%016x?cookie=%08x", volumeURL, fid.VolumeID, fid.FileKey, fid.Cookie)
				delReq, err := http.NewRequest(http.MethodDelete, targetURL, nil)
				if err == nil {
					delResp, err := http.DefaultClient.Do(delReq)
					if err == nil {
						delResp.Body.Close()
					}
				}
			}
		}
	}

	// Delete from metadata tree
	if _, err := f.Delete(path); err != nil {
		http.Error(w, fmt.Sprintf("Failed to delete entry: %v", err), http.StatusInternalServerError)
		return
	}

	// Save changes
	if err := f.Save(); err != nil {
		log.Printf("Warning: Failed to save metadata: %v", err)
	}

	log.Printf("Deleted path: %s", path)

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(map[string]interface{}{
		"status": "ok",
		"path":   path,
	})
}
