package main

import (
	"flag"
	"fmt"
	"log"
	"net/http"

	"github.com/Himanshu4432/krakenfs/pkg/filer"
)

func main() {
	port := flag.Int("port", 8888, "Filer server port number")
	masterURL := flag.String("master", "http://localhost:9333", "Master coordinator URL")
	metaPath := flag.String("meta", "./metadata.json", "Path to save filer metadata json file")
	flag.Parse()

	f := filer.NewFiler(*masterURL, *metaPath)
	if err := f.Load(); err != nil {
		log.Printf("Warning: Failed to load metadata from disk: %v. Starting clean.", err)
	}

	addr := fmt.Sprintf(":%d", *port)
	log.Printf("Starting Kraken Filer on %s pointing to Master %s", addr, *masterURL)
	if err := http.ListenAndServe(addr, f); err != nil {
		log.Fatalf("Filer server failed: %v", err)
	}
}
