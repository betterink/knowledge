FROM python:3-alpine
WORKDIR /discovery
RUN pip install --no-cache-dir zeroconf==0.154.1 ifaddr==0.2.0
COPY discovery.py .
USER nobody
CMD ["python", "-u", "discovery.py"]
