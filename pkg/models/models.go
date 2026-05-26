package models

import (
	"fmt"
	"strconv"
	"strings"
)

// FileID represents the parsed elements of a KrakenFS file identifier.
type FileID struct {
	VolumeID uint32 // ID of the volume container
	FileKey  uint64 // Unique offset-based key inside the volume
	Cookie   uint32 // Random security cookie
}

// String returns the string representation of a FileID: "VolumeID,FileKey,Cookie"
// where FileKey and Cookie are in hexadecimal.
func (f FileID) String() string {
	return fmt.Sprintf("%d,%016x,%08x", f.VolumeID, f.FileKey, f.Cookie)
}

// ParseFileID parses a FileID string representation.
func ParseFileID(fidStr string) (FileID, error) {
	parts := strings.Split(fidStr, ",")
	if len(parts) != 3 {
		return FileID{}, fmt.Errorf("invalid FileID format: %s", fidStr)
	}

	volID, err := strconv.ParseUint(parts[0], 10, 32)
	if err != nil {
		return FileID{}, fmt.Errorf("invalid VolumeID: %w", err)
	}

	key, err := strconv.ParseUint(parts[1], 16, 64)
	if err != nil {
		return FileID{}, fmt.Errorf("invalid FileKey: %w", err)
	}

	cookie, err := strconv.ParseUint(parts[2], 16, 32)
	if err != nil {
		return FileID{}, fmt.Errorf("invalid Cookie: %w", err)
	}

	return FileID{
		VolumeID: uint32(volID),
		FileKey:  key,
		Cookie:   uint32(cookie),
	}, nil
}

// AssignRequest is sent to the Master node to allocate a new FileID.
type AssignRequest struct {
	Count int `json:"count"` // Number of FileIDs requested (defaults to 1)
}

// AssignResponse is returned by the Master node after allocating a FileID.
type AssignResponse struct {
	FileID string   `json:"fid"`       // The generated FileID string
	URL    string   `json:"url"`       // The URL of the designated Volume Server
	Public string   `json:"publicUrl"` // The public URL (optional)
	Count  int      `json:"count"`     // Number of allocated IDs
	Error  string   `json:"error,omitempty"`
}

// VolumeLocation represents the location of a volume.
type VolumeLocation struct {
	URL       string `json:"url"`
	PublicURL string `json:"publicUrl"`
}

// LookupResponse is returned by the Master to locate volume servers holding a volume.
type LookupResponse struct {
	VolumeID  uint32           `json:"volumeId"`
	Locations []VolumeLocation `json:"locations"`
	Error     string           `json:"error,omitempty"`
}

// VolumeInfo describes a volume hosted on a Volume Server.
type VolumeInfo struct {
	VolumeID uint32 `json:"volumeId"`
	Size     uint64 `json:"size"`
}

// VolumeJoinRequest is sent by a Volume Server to register with the Master.
type VolumeJoinRequest struct {
	URL       string       `json:"url"`       // e.g. "http://localhost:8080"
	PublicURL string       `json:"publicUrl"` // e.g. "http://localhost:8080"
	Volumes   []VolumeInfo `json:"volumes"`
}

// VolumeJoinResponse is returned by the Master after registration.
type VolumeJoinResponse struct {
	Status string `json:"status"` // "ok" or error message
	Error  string `json:"error,omitempty"`
}

// VolumeServerInfo holds runtime information about a Volume Server.
type VolumeServerInfo struct {
	URL       string       `json:"url"`
	PublicURL string       `json:"publicUrl"`
	Volumes   []VolumeInfo `json:"volumes"`
}

// DirStatusResponse returns statistics and information about the storage cluster.
type DirStatusResponse struct {
	VolumeServers []VolumeServerInfo `json:"volumeServers"`
	TotalVolumes  int                `json:"totalVolumes"`
	Error         string             `json:"error,omitempty"`
}
