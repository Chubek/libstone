class Counter
  def initialize(value)
    @value = value
  end

  def add(amount)
    @value += amount
  end

  def value
    @value
  end
end

counter = Counter.new(0)
[1, 2, 3, 4, 5].each do |x|
  counter.add(x)
end
puts counter.value
