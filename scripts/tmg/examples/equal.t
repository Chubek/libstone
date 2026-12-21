/* Each recursive call extends the delayed middle recognizer. */
main: equal(()) eof = { <accepted> * } emit;
equal: proc(middle) <a> equal((<b> middle)) <c> | middle;
