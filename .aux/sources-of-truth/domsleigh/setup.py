from setuptools import setup, find_packages

setup(
    name="domsleigh",
    version="0.2.0",
    description="SLEIGH pspec, cspec, and slaspec parser",
    package_dir={"": "src"},
    packages=find_packages("src"),
    install_requires=["lxml>=4.9", "sly>=1.0", "pyyaml>=6.0", "pydantic>=2.5"],
)
