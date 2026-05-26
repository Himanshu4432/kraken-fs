package main

import (
	"flag"
	"fmt"
	"log"
	"net/http"
	"strconv"
	"strings"
	"time"

	"github.com/Himanshu4432/krakenfs/pkg/volume"
)

func main() {
	port := flag.Int("port", 8080, "Volume server port number")
	masterURL := flag.String("master", "http://localhost:9333", "Master server URL")
	volumesStr := flag.String("volumes", "1", "Comma-separated list of Volume IDs to host (e.g. 1,2,3)")
	dir := flag.String("dir", "./data", "Directory to store volume files")
	flag.Parse()

	vs := volume.NewVolumeServer(*dir, *port, *masterURL)

	vids := strings.Split(*volumesStr, ",")
	for _, vidStr := range vids {
		vidStr = strings.TrimSpace(vidStr)
		if vidStr == "" {
			continue
		}
		vid, err := strconv.ParseUint(vidStr, 10, 32)
		if err != nil {
			log.Fatalf("Invalid volume ID '%s': %v", vidStr, err)
		}
		if err := vs.AddVolume(uint32(vid)); err != nil {
			log.Fatalf("Failed to add volume %d: %v", vid, err)
		}
	}

	stopChan := make(chan struct{})
	go vs.StartHeartbeat(stopChan, 15*time.Second)

	addr := fmt.Sprintf(":%d", *port)
	log.Printf("Starting Kraken Volume server on %s hosting volumes [%s]", addr, *volumesStr)
	if err := http.ListenAndServe(addr, vs); err != nil {
		close(stopChan)
		log.Fatalf("Volume server failed: %v", err)
	}
}
