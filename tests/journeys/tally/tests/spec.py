import subprocess
import sys

said = subprocess.run([sys.argv[1], "tests/data/short.txt"], capture_output=True, text=True).stdout
print(said)
sys.exit(said != "2 lines, 3 words\n")
