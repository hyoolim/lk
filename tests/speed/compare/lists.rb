numbers = []
i = 0
while i < 200_000
  numbers << i
  i += 1
end
puts numbers.map { |v| v * 2 }.select { |v| v % 3 == 0 }.size
