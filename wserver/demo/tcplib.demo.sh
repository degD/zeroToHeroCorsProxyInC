
# Run demo scripts while inside demo/ directory.
# When creating a demo, only change compile command.
gcc -Wall -g tcplib.demo.c ../src/tcplib.c -o demo.out

# Do not change these lines.
echo "Demo compiled!"
./demo.out