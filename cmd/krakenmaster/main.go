package main

import (
	"flag"
	"fmt"
	"log"
	"net/http"

	"github.com/Himanshu4432/krakenfs/pkg/master"
)

func main() {
	port := flag.Int("port", 9333, "Master port number")
	flag.Parse()

	m := master.NewMaster()
	mux := http.NewServeMux()
	m.RegisterRoutes(mux)

	addr := fmt.Sprintf(":%d", *port)
	log.Printf("Starting Kraken Master on %s", addr)
	if err := http.ListenAndServe(addr, mux); err != nil {
		log.Fatalf("Master server failed: %v", err)
	}
}
