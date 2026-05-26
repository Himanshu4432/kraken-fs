package main

import (
	"bytes"
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"net/http"
	"os"
	"strings"
)

func main() {
	if len(os.Args) < 2 {
		printUsage()
		os.Exit(1)
	}

	subcommand := os.Args[1]
	switch subcommand {
	case "upload":
		handleUploadCmd()
	case "download":
		handleDownloadCmd()
	case "delete":
		handleDeleteCmd()
	case "list":
		handleListCmd()
	case "status":
		handleStatusCmd()
	default:
		fmt.Printf("Unknown subcommand: %s\n", subcommand)
		printUsage()
		os.Exit(1)
	}
}

func printUsage() {
	fmt.Println("Usage: kraken-cli <subcommand> [args]")
	fmt.Println("Subcommands:")
	fmt.Println("  upload    Uploads a file to Filer")
	fmt.Println("  download  Downloads a file from Filer")
	fmt.Println("  delete    Deletes a file or directory from Filer")
	fmt.Println("  list      Lists entries in a Filer directory")
	fmt.Println("  status    Checks the status of the Master cluster")
}

func handleUploadCmd() {
	uploadCmd := flag.NewFlagSet("upload", flag.ExitOnError)
	filer := uploadCmd.String("filer", "http://localhost:8888", "Filer server URL")
	file := uploadCmd.String("file", "", "Local file path to upload")
	path := uploadCmd.String("path", "", "Filer destination path (e.g. /photos/dog.jpg)")

	uploadCmd.Parse(os.Args[2:])

	if *file == "" || *path == "" {
		fmt.Println("Error: Both -file and -path flags are required.")
		uploadCmd.PrintDefaults()
		os.Exit(1)
	}

	data, err := os.ReadFile(*file)
	if err != nil {
		fmt.Printf("Failed to read local file %s: %v\n", *file, err)
		os.Exit(1)
	}

	targetURL := fmt.Sprintf("%s%s", *filer, *path)
	resp, err := http.Post(targetURL, "application/octet-stream", bytes.NewReader(data))
	if err != nil {
		fmt.Printf("Upload request to Filer failed: %v\n", err)
		os.Exit(1)
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		fmt.Printf("Failed to read response body: %v\n", err)
		os.Exit(1)
	}

	if resp.StatusCode != http.StatusOK {
		fmt.Printf("Filer rejected upload (Status %d): %s\n", resp.StatusCode, string(body))
		os.Exit(1)
	}

	var result map[string]interface{}
	json.Unmarshal(body, &result)

	fmt.Printf("Successfully uploaded %s to %s. FileID (fid): %s\n", *file, *path, result["fid"])
}

func handleDownloadCmd() {
	downloadCmd := flag.NewFlagSet("download", flag.ExitOnError)
	filer := downloadCmd.String("filer", "http://localhost:8888", "Filer server URL")
	path := downloadCmd.String("path", "", "Filer source file path (e.g. /photos/dog.jpg)")
	out := downloadCmd.String("out", "", "Local output file path")

	downloadCmd.Parse(os.Args[2:])

	if *path == "" || *out == "" {
		fmt.Println("Error: Both -path and -out flags are required.")
		downloadCmd.PrintDefaults()
		os.Exit(1)
	}

	targetURL := fmt.Sprintf("%s%s", *filer, *path)
	resp, err := http.Get(targetURL)
	if err != nil {
		fmt.Printf("Download request to Filer failed: %v\n", err)
		os.Exit(1)
	}
	defer resp.Body.Close()

	if resp.StatusCode != http.StatusOK {
		body, _ := io.ReadAll(resp.Body)
		fmt.Printf("Filer download failed (Status %d): %s\n", resp.StatusCode, string(body))
		os.Exit(1)
	}

	outFile, err := os.Create(*out)
	if err != nil {
		fmt.Printf("Failed to create local file %s: %v\n", *out, err)
		os.Exit(1)
	}
	defer outFile.Close()

	written, err := io.Copy(outFile, resp.Body)
	if err != nil {
		fmt.Printf("Failed to write to local file: %v\n", err)
		os.Exit(1)
	}

	fmt.Printf("Successfully downloaded %s to %s (%d bytes)\n", *path, *out, written)
}

func handleDeleteCmd() {
	deleteCmd := flag.NewFlagSet("delete", flag.ExitOnError)
	filer := deleteCmd.String("filer", "http://localhost:8888", "Filer server URL")
	path := deleteCmd.String("path", "", "Filer file/directory path to delete")

	deleteCmd.Parse(os.Args[2:])

	if *path == "" {
		fmt.Println("Error: -path flag is required.")
		deleteCmd.PrintDefaults()
		os.Exit(1)
	}

	targetURL := fmt.Sprintf("%s%s", *filer, *path)
	req, err := http.NewRequest(http.MethodDelete, targetURL, nil)
	if err != nil {
		fmt.Printf("Failed to construct delete request: %v\n", err)
		os.Exit(1)
	}

	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		fmt.Printf("Delete request to Filer failed: %v\n", err)
		os.Exit(1)
	}
	defer resp.Body.Close()

	body, _ := io.ReadAll(resp.Body)
	if resp.StatusCode != http.StatusOK {
		fmt.Printf("Filer rejected deletion (Status %d): %s\n", resp.StatusCode, string(body))
		os.Exit(1)
	}

	fmt.Printf("Successfully deleted %s from KrakenFS\n", *path)
}

func handleListCmd() {
	listCmd := flag.NewFlagSet("list", flag.ExitOnError)
	filer := listCmd.String("filer", "http://localhost:8888", "Filer server URL")
	path := listCmd.String("path", "/", "Filer directory path to list")

	listCmd.Parse(os.Args[2:])

	targetURL := fmt.Sprintf("%s%s", *filer, *path)
	if !strings.HasSuffix(targetURL, "/") {
		targetURL += "/"
	}

	resp, err := http.Get(targetURL)
	if err != nil {
		fmt.Printf("List request to Filer failed: %v\n", err)
		os.Exit(1)
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		fmt.Printf("Failed to read response body: %v\n", err)
		os.Exit(1)
	}

	if resp.StatusCode != http.StatusOK {
		fmt.Printf("Filer list failed (Status %d): %s\n", resp.StatusCode, string(body))
		os.Exit(1)
	}

	var result struct {
		Path     string `json:"path"`
		Children []struct {
			Name        string `json:"name"`
			IsDirectory bool   `json:"is_dir"`
			FileID      string `json:"fid,omitempty"`
		} `json:"children"`
	}

	if err := json.Unmarshal(body, &result); err != nil {
		fmt.Printf("Failed to parse list response JSON: %v\n", err)
		os.Exit(1)
	}

	fmt.Printf("Directory Listing for %s:\n", result.Path)
	if len(result.Children) == 0 {
		fmt.Println("  (empty)")
		return
	}

	for _, child := range result.Children {
		if child.IsDirectory {
			fmt.Printf("  [DIR]  %s/\n", child.Name)
		} else {
			fmt.Printf("  [FILE] %s  (fid: %s)\n", child.Name, child.FileID)
		}
	}
}

func handleStatusCmd() {
	statusCmd := flag.NewFlagSet("status", flag.ExitOnError)
	master := statusCmd.String("master", "http://localhost:9333", "Master server URL")

	statusCmd.Parse(os.Args[2:])

	targetURL := fmt.Sprintf("%s/dir/status", *master)
	resp, err := http.Get(targetURL)
	if err != nil {
		fmt.Printf("Status request to Master failed: %v\n", err)
		os.Exit(1)
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		fmt.Printf("Failed to read response body: %v\n", err)
		os.Exit(1)
	}

	if resp.StatusCode != http.StatusOK {
		fmt.Printf("Master status request failed (Status %d): %s\n", resp.StatusCode, string(body))
		os.Exit(1)
	}

	var status struct {
		VolumeServers []struct {
			URL     string `json:"url"`
			Volumes []struct {
				VolumeID uint32 `json:"volumeId"`
				Size     uint64 `json:"size"`
			} `json:"volumes"`
		} `json:"volumeServers"`
		TotalVolumes int `json:"totalVolumes"`
	}

	if err := json.Unmarshal(body, &status); err != nil {
		fmt.Printf("Failed to parse status JSON: %v\n", err)
		os.Exit(1)
	}

	fmt.Printf("KrakenFS Cluster Status:\n")
	fmt.Printf("  Total Volumes: %d\n", status.TotalVolumes)
	fmt.Printf("  Active Volume Servers: %d\n", len(status.VolumeServers))
	for _, vs := range status.VolumeServers {
		fmt.Printf("  - Server URL: %s\n", vs.URL)
		fmt.Printf("    Volumes (%d):\n", len(vs.Volumes))
		for _, vol := range vs.Volumes {
			fmt.Printf("      * Volume ID: %d, Data Size: %d bytes\n", vol.VolumeID, vol.Size)
		}
	}
}
