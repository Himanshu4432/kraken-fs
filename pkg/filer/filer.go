package filer

import (
	"encoding/json"
	"fmt"
	"os"
	"strings"
	"sync"
)

// FilerEntry represents a node in the hierarchical Filer directory tree.
type FilerEntry struct {
	Name        string                 `json:"name"`
	IsDirectory bool                   `json:"is_dir"`
	FileID      string                 `json:"fid,omitempty"`
	Children    map[string]*FilerEntry `json:"children,omitempty"`
}

// NewFilerEntry creates a new directory or file node.
func NewFilerEntry(name string, isDir bool, fid string) *FilerEntry {
	entry := &FilerEntry{
		Name:        name,
		IsDirectory: isDir,
		FileID:      fid,
	}
	if isDir {
		entry.Children = make(map[string]*FilerEntry)
	}
	return entry
}

// Filer coordinates file-system path to FileID metadata mapping.
type Filer struct {
	mu        sync.RWMutex
	root      *FilerEntry
	masterURL string
	metaPath  string
}

// NewFiler initializes a new Filer instance.
func NewFiler(masterURL string, metaPath string) *Filer {
	return &Filer{
		root:      NewFilerEntry("/", true, ""),
		masterURL: masterURL,
		metaPath:  metaPath,
	}
}

// splitPath breaks a clean path into individual directory components.
func splitPath(path string) []string {
	cleanPath := strings.Trim(path, "/")
	if cleanPath == "" {
		return []string{}
	}
	return strings.Split(cleanPath, "/")
}

// Lookup finds the entry at the specified path.
func (f *Filer) Lookup(path string) (*FilerEntry, error) {
	f.mu.RLock()
	defer f.mu.RUnlock()

	parts := splitPath(path)
	curr := f.root

	for _, part := range parts {
		if !curr.IsDirectory {
			return nil, fmt.Errorf("path component '%s' is not a directory", curr.Name)
		}
		next, exists := curr.Children[part]
		if !exists {
			return nil, fmt.Errorf("path '%s' not found", path)
		}
		curr = next
	}

	return curr, nil
}

// Insert adds a file or directory entry at the specified path.
func (f *Filer) Insert(path string, isDir bool, fid string) error {
	f.mu.Lock()
	defer f.mu.Unlock()

	parts := splitPath(path)
	if len(parts) == 0 {
		return fmt.Errorf("cannot overwrite root directory")
	}

	curr := f.root
	// Traverse to the parent directory
	for i := 0; i < len(parts)-1; i++ {
		part := parts[i]
		next, exists := curr.Children[part]
		if !exists {
			// Auto-create intermediate directories (like mkdir -p)
			next = NewFilerEntry(part, true, "")
			curr.Children[part] = next
		} else if !next.IsDirectory {
			return fmt.Errorf("path component '%s' is a file, not a directory", part)
		}
		curr = next
	}

	lastPart := parts[len(parts)-1]
	curr.Children[lastPart] = NewFilerEntry(lastPart, isDir, fid)
	return nil
}

// Delete removes the entry at the specified path.
func (f *Filer) Delete(path string) (*FilerEntry, error) {
	f.mu.Lock()
	defer f.mu.Unlock()

	parts := splitPath(path)
	if len(parts) == 0 {
		return nil, fmt.Errorf("cannot delete root directory")
	}

	curr := f.root
	for i := 0; i < len(parts)-1; i++ {
		part := parts[i]
		next, exists := curr.Children[part]
		if !exists || !next.IsDirectory {
			return nil, fmt.Errorf("path '%s' not found", path)
		}
		curr = next
	}

	lastPart := parts[len(parts)-1]
	deletedEntry, exists := curr.Children[lastPart]
	if !exists {
		return nil, fmt.Errorf("path '%s' not found", path)
	}

	delete(curr.Children, lastPart)
	return deletedEntry, nil
}

// Save marshals and writes the directory tree metadata to disk.
func (f *Filer) Save() error {
	f.mu.RLock()
	defer f.mu.RUnlock()

	data, err := json.MarshalIndent(f.root, "", "  ")
	if err != nil {
		return fmt.Errorf("failed to marshal metadata: %w", err)
	}

	if err := os.WriteFile(f.metaPath, data, 0644); err != nil {
		return fmt.Errorf("failed to write metadata file %s: %w", f.metaPath, err)
	}
	return nil
}

// Load reads and reconstructs the directory tree metadata from disk.
func (f *Filer) Load() error {
	f.mu.Lock()
	defer f.mu.Unlock()

	if _, err := os.Stat(f.metaPath); os.IsNotExist(err) {
		// Metadata file doesn't exist yet, start with a clean root
		f.root = NewFilerEntry("/", true, "")
		return nil
	}

	data, err := os.ReadFile(f.metaPath)
	if err != nil {
		return fmt.Errorf("failed to read metadata file: %w", err)
	}

	var root FilerEntry
	if err := json.Unmarshal(data, &root); err != nil {
		return fmt.Errorf("failed to unmarshal metadata: %w", err)
	}

	f.root = &root
	f.root.EnsureInitialized()
	return nil
}

// EnsureInitialized recursively initializes Child maps for directories.
func (e *FilerEntry) EnsureInitialized() {
	if e.IsDirectory && e.Children == nil {
		e.Children = make(map[string]*FilerEntry)
	}
	for _, child := range e.Children {
		child.EnsureInitialized()
	}
}
