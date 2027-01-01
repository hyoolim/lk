m = {}
i = 0
while i < 200_000
  k = (i % 1000).to_s
  m[k] = m.fetch(k, 0) + 1
  i += 1
end
puts m.size
