package main

import (
	"os"
	"os/exec"
)

func main() {
	c := os.Getenv("CMD")
	exec.Command(c).Run()
}
