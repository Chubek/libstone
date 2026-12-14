To rotate even-numbered pages by 90 degrees and odd-numbered pages by 270 degrees in a PDF file, you can use the command-line tool **QPDF**. This tool is efficient for batch processing and offers precise control over page rotations.([Baeldung][1])

### 🔧 Using QPDF (Recommended)

**QPDF** version 9.1.0 and above supports rotating specific pages using the `--rotate` option.([GitHub][2])

**Steps:**

1. **Install QPDF**:

   * **Linux (Ubuntu/Debian)**:

     ```bash
     sudo apt install qpdf
     ```
   * **macOS**:

     ```bash
     brew install qpdf
     ```
   * **Windows**:

     * Download the installer from the [QPDF GitHub releases page](https://github.com/qpdf/qpdf/releases) and follow the installation instructions.

2. **Rotate Even Pages by 90 Degrees**:

   ```bash
   qpdf input.pdf --rotate=90:even -- output_even.pdf
   ```



3. **Rotate Odd Pages by 270 Degrees**:

   ```bash
   qpdf output_even.pdf --rotate=270:odd -- output_final.pdf
   ```



This sequence first rotates all even-numbered pages by 90 degrees and then rotates the odd-numbered pages by 270 degrees, resulting in `output_final.pdf` with the desired orientation.

**Note**: Ensure that you're using QPDF version 9.1.0 or later, as earlier versions may not support the `--rotate` option for specific page selections.([GitHub][2])

### 🖥️ Using PDFill PDF Tools (Windows GUI)

If you prefer a graphical interface and are using Windows, **PDFill PDF Tools** offers a user-friendly way to rotate specific pages.([PDFill][3])

**Steps:**

1. **Download and Install PDFill PDF Tools**:

   * Visit the [PDFill website](https://www.pdfill.com/pdf_tools_free.html) and download the free PDF Tools.

2. **Open PDFill PDF Tools**:

   * Launch the application and select the "Rotate or Crop PDF Pages" option.([PDFill][4])

3. **Select Your PDF File**:

   * Click "Add a PDF File" and choose the PDF you wish to modify.

4. **Rotate Even Pages**:

   * In the "Page Range" section, select "Even Pages Only".
   * Set the rotation angle to 90 degrees.
   * Click "Save As" to save the intermediate file.([docs.driveworkspro.com][5])

5. **Rotate Odd Pages**:

   * Repeat the process: open the intermediate file, select "Odd Pages Only", set the rotation angle to 270 degrees, and save the final output.

This method provides a straightforward way to rotate pages without using command-line tools.([Baeldung][1])

### 🌐 Online Tools (Manual Selection)

If you prefer an online solution and are willing to manually select pages:

* **Smallpdf**: [Rotate PDF](https://smallpdf.com/rotate-pdf)
* **PDF2Go**: [Rotate PDF](https://www.pdf2go.com/rotate-pdf)
* **FacePDF**: [Rotate PDF](https://www.facepdf.com/rotate-pdf)([Smallpdf][6], [Convert PDF files online][7], [facepdf.com][8])

**Steps:**

1. Upload your PDF file to the chosen online tool.
2. Manually select even-numbered pages and rotate them by 90 degrees.
3. Manually select odd-numbered pages and rotate them by 270 degrees.
4. Download the modified PDF.([coherentpdf.com][9])

**Note**: Online tools may not offer batch processing for even and odd pages separately, so manual selection is required.

---

**Summary**:

* **QPDF**: Best for automated, command-line processing.
* **PDFill PDF Tools**: Ideal for Windows users preferring a GUI.
* **Online Tools**: Convenient for quick edits, but manual selection is needed.([PDFill][3])

Choose the method that best fits your comfort level and operating system. If you need further assistance or have questions about a specific method, feel free to ask!

[1]: https://www.baeldung.com/linux/pdf-cli-page-rotation?utm_source=chatgpt.com "How to Rotate a Page in a PDF File From the Command Line in Linux"
[2]: https://github.com/qpdf/qpdf/issues/132?utm_source=chatgpt.com "How to rotate page(s) ? · Issue #132 · qpdf/qpdf - GitHub"
[3]: https://www.pdfill.com/pdf_batch_command.html?utm_source=chatgpt.com "PDF Batch Command Line - PDFill"
[4]: https://www.pdfill.com/pdftool_rotate_crop.html?utm_source=chatgpt.com "Rotate or Crop PDF Pages Online/Desktop for Free - PDFill"
[5]: https://docs.driveworkspro.com/topic/PDFTaskPDFRotatePage?utm_source=chatgpt.com "PDF: Rotate Page(s) (DriveWorks Documentation)"
[6]: https://smallpdf.com/rotate-pdf?utm_source=chatgpt.com "Rotate PDF Pages Online | Flip & Adjust PDFs Easily for Free"
[7]: https://www.pdf2go.com/rotate-pdf?utm_source=chatgpt.com "Rotate PDF - Rotate your PDF pages online - PDF2Go"
[8]: https://www.facepdf.com/rotate-pdf?utm_source=chatgpt.com "Rotate PDF File Online | Rotate Document in PDF - FacePDF"
[9]: https://www.coherentpdf.com/cpdfmanual.pdf?utm_source=chatgpt.com "[PDF] Coherent PDF Command Line Tools User Manual"

