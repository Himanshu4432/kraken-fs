package filer

import (
	"fmt"
	"strings"
	"sync"
)

type FilerEntry struct {
	Name        string                 `json:"name"`
	IsDirectory bool                   `json:"is_dir"`
	FileID      string                 `json:"fid,omitempty"`
	Children    map[string]*FilerEntry `json:"children,omitempty"`
}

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

type Filer struct {
	mu        sync.RWMutex
	root      *FilerEntry
	masterURL string
	metaPath  string
}

func NewFiler(masterURL string, metaPath string) *Filer {
	return &Filer{
		root:      NewFilerEntry("/", true, ""),
		masterURL: masterURL,
		metaPath:  metaPath,
	}
}

func splitPath(path string) []string {
	cleanPath := strings.Trim(path, "/")
	if cleanPath == "" {
		return []string{}
	}
	return strings.Split(cleanPath, "/")
}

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

func (f *Filer) Insert(path string, isDir bool, fid string) error {
	f.mu.Lock()
	defer f.mu.Unlock()

	parts := splitPath(path)
	if len(parts) == 0 {
		return fmt.Errorf("cannot overwrite root directory")
	}

	curr := f.root
	for i := 0; i < len(parts)-1; i++ {
		part := parts[i]
		next, exists := curr.Children[part]
		if !exists {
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
