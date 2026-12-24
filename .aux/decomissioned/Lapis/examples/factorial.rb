def factorial(n)
  return 1 if n < 2
  n * factorial(n - 1)
end

[1, 2, 3, 4, 5, 6].map { |n| factorial(n) }.each do |x|
  puts x
end
