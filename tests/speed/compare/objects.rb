class P
  attr_reader :x, :y

  def initialize(x, y)
    @x = x
    @y = y
  end

  def plus(o)
    P.new(@x + o.x, @y + o.y)
  end
end

a = P.new(1, 2)
b = P.new(2, 3)
i = 0
while i < 200_000
  a = a.plus(b)
  i += 1
end
puts a.x
