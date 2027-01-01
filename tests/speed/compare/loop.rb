s = 0
i = 0
while i < 2_000_000
  s += i % 7
  i += 1
end
puts s
