#!/bin/bash

ip="127.0.0.1"

# Kill all running instances of the Virtual Node
pkill -9 -f "./a.out $ip 10001"
pkill -9 -f "./a.out $ip 10002"
pkill -9 -f "./a.out $ip 10003"
pkill -9 -f "./a.out $ip 10004"
pkill -9 -f "./a.out $ip 10005"
pkill -9 -f "./a.out $ip 10006"