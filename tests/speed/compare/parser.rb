# frozen_string_literal: true

class Parser
  def initialize(text)
    @text = text
    @size = text.size
    @pos = 0
  end

  def value
    skip
    case @text[@pos]
    when '"' then word
    when '{' then map
    when '[' then list
    when 't'
      @pos += 4
      true
    when 'f'
      @pos += 5
      false
    when 'n'
      @pos += 4
      nil
    else number
    end
  end

  private

  def skip
    @pos += 1 while @pos < @size && (@text[@pos] == ' ' || @text[@pos] == "\n")
  end

  def word
    @pos += 1
    start = @pos
    escaped = false
    while @text[@pos] != '"'
      if @text[@pos] == '\\'
        @pos += 1
        escaped = true
      end
      @pos += 1
    end
    s = @text[start...@pos]
    @pos += 1
    escaped ? s.gsub('\\"', '"') : s
  end

  def number
    start = @pos
    dot = false
    while @pos < @size && !',]} '.include?(@text[@pos])
      dot = true if @text[@pos] == '.'
      @pos += 1
    end
    s = @text[start...@pos]
    dot ? s.to_f : s.to_i
  end

  def map
    m = {}
    @pos += 1
    skip
    while @text[@pos] != '}'
      skip
      k = word
      skip
      @pos += 1
      m[k] = value
      skip
      @pos += 1 if @text[@pos] == ','
    end
    @pos += 1
    m
  end

  def list
    items = []
    @pos += 1
    skip
    while @text[@pos] != ']'
      items << value
      skip
      @pos += 1 if @text[@pos] == ','
    end
    @pos += 1
    items
  end
end

parts = (0...1500).map do |i|
  %({"id": #{i}, "name": "item \\"#{i * 7919 % 1000}\\"", "price": #{i % 50}) +
    '.25, "tags": ["red", "large"], "open": true, "more": null}'
end
text = "[#{parts.join(",\n ")}]"
items = Parser.new(text).value
puts "#{text.size} #{items.size} #{items[7]['name']} #{items.sum { |item| item['id'] }}"
