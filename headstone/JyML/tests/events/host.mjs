export const result = good => good ? Promise.resolve(41n) : Promise.reject(new Error("host refusal"));
export const increment = promise => promise.then(value => value + 1n);
