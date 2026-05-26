package main

import (
	"flag"
	"fmt"
	"os"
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

	fmt.Printf("[Dummy] Uploading %s to filer %s at path %s\n", *file, *filer, *path)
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

	fmt.Printf("[Dummy] Downloading %s from filer %s to local file %s\n", *path, *filer, *out)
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

	fmt.Printf("[Dummy] Deleting %s from filer %s\n", *path, *filer)
}

func handleListCmd() {
	listCmd := flag.NewFlagSet("list", flag.ExitOnError)
	filer := listCmd.String("filer", "http://localhost:8888", "Filer server URL")
	path := listCmd.String("path", "/", "Filer directory path to list")

	listCmd.Parse(os.Args[2:])

	fmt.Printf("[Dummy] Listing path %s from filer %s\n", *path, *filer)
}

func handleStatusCmd() {
	statusCmd := flag.NewFlagSet("status", flag.ExitOnError)
	master := statusCmd.String("master", "http://localhost:9333", "Master server URL")

	statusCmd.Parse(os.Args[2:])

	fmt.Printf("[Dummy] Checking status of master at %s\n", *master)
}
