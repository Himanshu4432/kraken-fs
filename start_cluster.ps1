Write-Host "Starting KrakenFS Local Cluster..." -ForegroundColor Green

# Create directories
New-Item -ItemType Directory -Force -Path ./data/node1
New-Item -ItemType Directory -Force -Path ./data/node2

Write-Host "1. Launching Master Server on port 9333..."
Start-Process powershell -ArgumentList "-NoExit", "-Command", "go run cmd/krakenmaster/main.go -port=9333"

Start-Sleep -Seconds 1

Write-Host "2. Launching Volume Server 1 on port 8080 (Volumes: 1, 2)..."
Start-Process powershell -ArgumentList "-NoExit", "-Command", "go run cmd/krakenvolume/main.go -port=8080 -master=http://localhost:9333 -volumes=1,2 -dir=./data/node1"

Write-Host "3. Launching Volume Server 2 on port 8081 (Volumes: 3, 4)..."
Start-Process powershell -ArgumentList "-NoExit", "-Command", "go run cmd/krakenvolume/main.go -port=8081 -master=http://localhost:9333 -volumes=3,4 -dir=./data/node2"

Start-Sleep -Seconds 1

Write-Host "4. Launching Filer Server on port 8888..."
Start-Process powershell -ArgumentList "-NoExit", "-Command", "go run cmd/krakenfiler/main.go -port=8888 -master=http://localhost:9333"

Write-Host "Cluster successfully launched!" -ForegroundColor Green
Write-Host "Use kraken-cli to upload, download, and manage files."
